#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"


#include "desktop/services/diff_file_inspector.hpp"
#include "desktop/services/diff_image_provider.hpp"
#include "desktop/services/external_open_policy.hpp"
#include <QBuffer>
#include <iostream>
#include <fstream>
#include <QQmlContext>
#include <QTest>
#include <QImage>

namespace
{
    std::string makeTestPngBytes(int width, int height, QColor fillColor, bool drawRedBox = false)
    {
        QImage img(width, height, QImage::Format_ARGB32);
        img.fill(fillColor);
        if (drawRedBox)
        {
            for (int y = 0; y < height / 2; ++y)
            {
                for (int x = 0; x < width / 2; ++x)
                {
                    img.setPixelColor(x, y, QColor(220, 38, 38, 255));
                }
            }
        }
        QByteArray ba;
        QBuffer buf(&ba);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        return std::string(ba.constData(), static_cast<std::size_t>(ba.size()));
    }

    // Builds a minimal valid uncompressed (stored) ZIP archive with the given entries.
    std::string makeTestZipBytes(const std::vector<std::pair<std::string, std::string>>& files)
    {
        auto pushLE16 = [](std::string& s, std::uint16_t v)
        {
            s.push_back(static_cast<char>(v & 0xFF));
            s.push_back(static_cast<char>((v >> 8) & 0xFF));
        };
        auto pushLE32 = [](std::string& s, std::uint32_t v)
        {
            s.push_back(static_cast<char>(v & 0xFF));
            s.push_back(static_cast<char>((v >> 8) & 0xFF));
            s.push_back(static_cast<char>((v >> 16) & 0xFF));
            s.push_back(static_cast<char>((v >> 24) & 0xFF));
        };
        auto simpleHash = [](const std::string& data) -> std::uint32_t
        {
            std::uint32_t h = 2166136261u;
            for (unsigned char c : data) h = (h ^ c) * 16777619u;
            return h;
        };

        std::string zip;
        struct CdRec { std::string name; std::uint32_t crc; std::uint32_t size; std::uint32_t offset; };
        std::vector<CdRec> records;

        for (const auto& [name, content] : files)
        {
            const std::uint32_t offset = static_cast<std::uint32_t>(zip.size());
            const std::uint32_t crc = simpleHash(content);
            const std::uint32_t sz = static_cast<std::uint32_t>(content.size());
            pushLE32(zip, 0x04034b50u);
            pushLE16(zip, 20); pushLE16(zip, 0); pushLE16(zip, 0); pushLE16(zip, 0); pushLE16(zip, 0);
            pushLE32(zip, crc); pushLE32(zip, sz); pushLE32(zip, sz);
            pushLE16(zip, static_cast<std::uint16_t>(name.size())); pushLE16(zip, 0);
            zip.append(name);
            zip.append(content);
            records.push_back({name, crc, sz, offset});
        }

        const std::uint32_t cdOffset = static_cast<std::uint32_t>(zip.size());
        for (const auto& r : records)
        {
            pushLE32(zip, 0x02014b50u);
            pushLE16(zip, 20); pushLE16(zip, 20); pushLE16(zip, 0); pushLE16(zip, 0);
            pushLE16(zip, 0); pushLE16(zip, 0);
            pushLE32(zip, r.crc); pushLE32(zip, r.size); pushLE32(zip, r.size);
            pushLE16(zip, static_cast<std::uint16_t>(r.name.size()));
            pushLE16(zip, 0); pushLE16(zip, 0); pushLE16(zip, 0); pushLE16(zip, 0);
            pushLE32(zip, 0); pushLE32(zip, r.offset);
            zip.append(r.name);
        }
        const std::uint32_t cdSize = static_cast<std::uint32_t>(zip.size()) - cdOffset;

        pushLE32(zip, 0x06054b50u);
        pushLE16(zip, 0); pushLE16(zip, 0);
        pushLE16(zip, static_cast<std::uint16_t>(records.size()));
        pushLE16(zip, static_cast<std::uint16_t>(records.size()));
        pushLE32(zip, cdSize);
        pushLE32(zip, cdOffset);
        pushLE16(zip, 0);
        return zip;
    }

    class MockBlobGitOps final : public MockFullGitOps
    {
    public:
        std::map<std::string, gf::git::bo::FileBlob> blobsByRev;

        std::expected<gf::git::bo::FileBlob, gf::git::ports::GitOpsError>
        getFileBlob(const std::filesystem::path&, const std::string& revision, const std::string&, std::size_t) override
        {
            if (const auto it = blobsByRev.find(revision); it != blobsByRev.end())
            {
                return it->second;
            }
            return std::unexpected(gf::git::ports::GitOpsError{
                .kind = gf::git::ports::GitOpsError::Kind::PathNotFound,
                .exitCode = 1,
                .message = "not found",
                .command = "git show"
            });
        }
    };
} // namespace


TEST_CASE (
"DiffViewModel - Context lines, Markdown preview, Rich Diff e evidenziazione multi-riga"
,
"[desktop][viewmodels][diff][markdown]"
)
 {
    ensureQtApp();

    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);

    const QString repoPath = QString::fromStdString(std::filesystem::temp_directory_path().string());

    CHECK(diffVm.contextLines() == 10);
    CHECK_FALSE(diffVm.isFullContext());
    CHECK_FALSE(diffVm.isMarkdown());
    CHECK_FALSE(diffVm.isMarkdownRendered());
    CHECK(diffVm.showMarkdownRichDiff());

    SECTION("Controllo dinamico delle righe di contesto e full-context toggle") {
        QSignalSpy ctxSpy(&diffVm, &DiffViewModel::contextLinesChanged);
        QSignalSpy loadedSpy(&diffVm, &DiffViewModel::diffLoaded);

        gf::git::bo::DiffHunk hunk;
        hunk.header = "@@ -1,2 +1,2 @@";
        hunk.oldStartLine = 1;
        hunk.newStartLine = 1;
        hunk.lines = {
            {.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "int a = 1;"},
            {.kind = gf::git::bo::DiffLineKind::Addition, .oldLineNumber = std::nullopt, .newLineNumber = 2, .content = "int b = 2;"}
        };
        mockOps.diffToReturn.oldPath = "src/main.cpp";
        mockOps.diffToReturn.newPath = "src/main.cpp";
        mockOps.diffToReturn.additionsCount = 1;
        mockOps.diffToReturn.hunks = {hunk};

        REQUIRE(diffVm.loadDiff(repoPath, "src/main.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 10);
        CHECK(loadedSpy.count() == 1);

        diffVm.setContextLines(25);
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.contextLines() == 25);
        CHECK(mockOps.lastContextLinesRequested == 25);
        CHECK(ctxSpy.count() == 1);
        CHECK(loadedSpy.count() == 2);

        diffVm.expandContext(15);
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.contextLines() == 40);
        CHECK(mockOps.lastContextLinesRequested == 40);
        CHECK(ctxSpy.count() == 2);

        diffVm.toggleFullContext();
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.contextLines() == -1);
        CHECK(diffVm.isFullContext());
        CHECK(mockOps.lastContextLinesRequested == -1);

        diffVm.toggleFullContext();
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.contextLines() == 40);
        CHECK_FALSE(diffVm.isFullContext());
        CHECK(mockOps.lastContextLinesRequested == 40);
    }

    SECTION("Il contesto cambiato dalla toolbar vale solo per il file aperto: gli altri usano il default") {
        gf::git::bo::DiffHunk hunk;
        hunk.header = "@@ -1,1 +1,2 @@";
        hunk.oldStartLine = 1;
        hunk.newStartLine = 1;
        hunk.lines = {
            {.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "a"},
            {.kind = gf::git::bo::DiffLineKind::Addition, .oldLineNumber = std::nullopt, .newLineNumber = 2, .content = "b"}
        };
        mockOps.diffToReturn.additionsCount = 1;
        mockOps.diffToReturn.hunks = {hunk};

        diffVm.setDefaultContextLines(25);
        CHECK(diffVm.defaultContextLines() == 25);
        CHECK(diffVm.contextLines() == 25);

        REQUIRE(diffVm.loadDiff(repoPath, "a.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 25);

        // Toolbar change on a.cpp, kept by its reloads (refresh, staged/unstaged switch)
        diffVm.setContextLines(3);
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 3);
        REQUIRE(diffVm.loadDiff(repoPath, "a.cpp", "staged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 3);

        // Another file starts from the default again
        REQUIRE(diffVm.loadDiff(repoPath, "b.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.contextLines() == 25);
        CHECK(mockOps.lastContextLinesRequested == 25);

        // The same file in another commit, too
        diffVm.toggleFullContext();
        REQUIRE(diffVm.waitForIdle());
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc123", "b.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 25);

        // Reopening after close starts from the default
        diffVm.setContextLines(50);
        REQUIRE(diffVm.waitForIdle());
        diffVm.clear();
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc123", "b.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(mockOps.lastContextLinesRequested == 25);

        // "Full file" as default
        diffVm.setDefaultContextLines(-1);
        REQUIRE(diffVm.waitForIdle());
        REQUIRE(diffVm.loadDiff(repoPath, "c.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isFullContext());
        CHECK(mockOps.lastContextLinesRequested == -1);
    }

    SECTION("I default di vista, a capo e anteprime arrivano dalle impostazioni") {
        QSignalSpy defaultsSpy(&diffVm, &DiffViewModel::diffDefaultsChanged);
        CHECK(diffVm.viewMode() == QStringLiteral("split"));
        diffVm.setDefaultViewMode(QStringLiteral("hunk"));
        CHECK(diffVm.viewMode() == QStringLiteral("hunk"));
        diffVm.setDefaultViewMode(QStringLiteral("blame")); // not a valid default
        CHECK(diffVm.viewMode() == QStringLiteral("hunk"));

        CHECK_FALSE(diffVm.defaultWrapCode());
        CHECK(diffVm.defaultWrapMarkdown());
        diffVm.setDefaultWrap(true, false);
        CHECK(diffVm.defaultWrapCode());
        CHECK_FALSE(diffVm.defaultWrapMarkdown());
        CHECK(defaultsSpy.count() == 1);
    }

    SECTION("Markdown preview, TOC, blocchi box-drawing, Rich Diff e stato multi-riga negli hunk") {
        const std::string mdContent =
            "# Architettura\n"
            "\n"
            "Testo con class e https://example.com\n"
            "\n"
            "```text\n"
            "file-service/\n"
            "├── cmd/\n"
            "├── tree/   # folders\n"
            "└── README.md\n"
            "```\n"
            "\n"
            "```go\n"
            "func main() {}\n"
            "```\n"
            "\n"
            "| Modulo | Stato |\n"
            "| --- | --- |\n"
            "| Core | OK |\n";

        mockOps.fileContentToReturn = mdContent;

        gf::git::bo::DiffHunk mdHunk;
        mdHunk.header = "@@ -1,18 +1,18 @@";
        mdHunk.oldStartLine = 1;
        mdHunk.newStartLine = 1;
        mdHunk.lines = {
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 1,  .newLineNumber = 1,  .content = "# Architettura"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 3,  .newLineNumber = 3,  .content = "Testo con class e https://example.com"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 5,  .newLineNumber = 5,  .content = "```text"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 6,  .newLineNumber = 6,  .content = "file-service/"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 7,  .newLineNumber = 7,  .content = "├── cmd/"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 8,  .newLineNumber = 8,  .content = "├── tree/   # folders"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 10, .newLineNumber = 10, .content = "```"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 12, .newLineNumber = 12, .content = "```go"},
            {.kind = gf::git::bo::DiffLineKind::Addition, .oldLineNumber = std::nullopt, .newLineNumber = 13, .content = "func main() {}"},
            {.kind = gf::git::bo::DiffLineKind::Context,  .oldLineNumber = 14, .newLineNumber = 14, .content = "```"}
        };
        mockOps.diffToReturn.oldPath = "README.md";
        mockOps.diffToReturn.newPath = "README.md";
        mockOps.diffToReturn.additionsCount = 1;
        mockOps.diffToReturn.deletionsCount = 0;
        mockOps.diffToReturn.hunks = {mdHunk};

        REQUIRE(diffVm.loadDiff(repoPath, "README.md", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isMarkdown());
        CHECK(diffVm.markdownSource() == QString::fromStdString(mdContent));
        REQUIRE(diffVm.markdownToc().size() == 1);
        CHECK(diffVm.markdownToc()[0].toMap()[QStringLiteral("anchor")].toString() == QStringLiteral("architettura"));

        bool foundTreeCard = false;
        bool foundGoCard = false;
        bool foundTable = false;
        for (const QVariant& item : diffVm.markdownBlocks()) {
            const QVariantMap blk = item.toMap();
            const QString kind = blk[QStringLiteral("kind")].toString();
            if (kind == QStringLiteral("code")) {
                const QString lang = blk[QStringLiteral("languageTag")].toString();
                if (lang == QStringLiteral("text")) {
                    foundTreeCard = true;
                    CHECK(blk[QStringLiteral("rawText")].toString().contains(QStringLiteral("├── cmd/")));
                    CHECK(blk[QStringLiteral("html")].toString().contains(QStringLiteral("├──")));
                    CHECK_FALSE(blk[QStringLiteral("html")].toString().contains(QStringLiteral("#7F848E")));
                } else if (lang == QStringLiteral("go")) {
                    foundGoCard = true;
                    CHECK(blk[QStringLiteral("changeStatus")].toString() == QStringLiteral("added"));
                }
            } else if (kind == QStringLiteral("table")) {
                foundTable = true;
            }
        }
        CHECK(foundTreeCard);
        CHECK(foundGoCard);
        CHECK(foundTable);

        // Verify hunk line highlighting respects multi-line Markdown fence state
        bool proseWithoutKeywordColor = false;
        bool goLineWithKeywordColor = false;
        for (int row = 0; row < diffVm.linesModel()->rowCount(); ++row) {
            QModelIndex idx = diffVm.linesModel()->index(row, 0);
            QString raw = diffVm.linesModel()->data(idx, DiffLineListModel::ContentRole).toString();
            QString rich = diffVm.linesModel()->data(idx, DiffLineListModel::RichContentRole).toString();
            if (raw.contains(QStringLiteral("Testo con class"))) {
                proseWithoutKeywordColor = !rich.contains(QStringLiteral("#C678DD"));
            } else if (raw == QStringLiteral("func main() {}")) {
                goLineWithKeywordColor = rich.contains(QStringLiteral("#C678DD"));
            }
        }
        CHECK(proseWithoutKeywordColor);
        CHECK(goLineWithKeywordColor);

        // Sticky rendered mode across non-md -> md transitions
        QSignalSpy renderedSpy(&diffVm, &DiffViewModel::markdownRenderedChanged);
        diffVm.setMarkdownRendered(true);
        CHECK(diffVm.isMarkdownRendered());
        CHECK(renderedSpy.count() == 1);

        QSignalSpy richDiffSpy(&diffVm, &DiffViewModel::showMarkdownRichDiffChanged);
        diffVm.setShowMarkdownRichDiff(false);
        CHECK_FALSE(diffVm.showMarkdownRichDiff());
        CHECK(richDiffSpy.count() == 1);

        // Load a C++ file -> isMarkdownRendered becomes false automatically
        mockOps.fileContentToReturn.clear();
        gf::git::bo::DiffHunk cppHunk;
        cppHunk.header = "@@ -1,1 +1,1 @@";
        cppHunk.lines = {{.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 1, .content = "int x = 0;"}};
        mockOps.diffToReturn.oldPath = "src/app.cpp";
        mockOps.diffToReturn.newPath = "src/app.cpp";
        mockOps.diffToReturn.hunks = {cppHunk};

        REQUIRE(diffVm.loadDiff(repoPath, "src/app.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK_FALSE(diffVm.isMarkdown());
        CHECK_FALSE(diffVm.isMarkdownRendered());
        CHECK(diffVm.markdownBlocks().isEmpty());

        // Switching back to .md remembers sticky rendered preference
        mockOps.fileContentToReturn = "# Docs\n";
        gf::git::bo::DiffHunk docsHunk;
        docsHunk.header = "@@ -1,1 +1,1 @@";
        docsHunk.lines = {{.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 1, .content = "# Docs"}};
        mockOps.diffToReturn.oldPath = "DOCS.md";
        mockOps.diffToReturn.newPath = "DOCS.md";
        mockOps.diffToReturn.hunks = {docsHunk};

        REQUIRE(diffVm.loadDiff(repoPath, "DOCS.md", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isMarkdown());
        CHECK(diffVm.isMarkdownRendered());
    }
}

TEST_CASE("DiffViewModel and DiffFileInspector preview images, archives, and binary files", "[viewmodel][diff][binary]")
{
    ensureQtApp();

    SECTION("Modified PNG image exposes dimensions, pixel diff, and image provider URLs")
    {
        MockBlobGitOps mockOps;
        mockOps.diffToReturn.oldPath = "assets/banner.png";
        mockOps.diffToReturn.newPath = "assets/banner.png";
        mockOps.diffToReturn.isBinary = true;

        const std::string oldPng = makeTestPngBytes(32, 32, QColor(15, 23, 42, 255), false);
        const std::string newPng = makeTestPngBytes(32, 32, QColor(15, 23, 42, 255), true);
        mockOps.blobsByRev[":0"] = gf::git::bo::FileBlob{.bytes = oldPng, .totalSize = oldPng.size()};
        mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = newPng, .totalSize = newPng.size()};

        gf::git::bl::GitDiffService diffService(mockOps);
        DiffViewModel vm(diffService);

        REQUIRE(vm.loadDiff(QString::fromStdString(std::filesystem::temp_directory_path().string()),
                            QStringLiteral("assets/banner.png"), QStringLiteral("unstaged")));
        REQUIRE(vm.waitForIdle());

        CHECK(vm.isBinary());
        CHECK(vm.isRichPreviewRendered());
        CHECK(vm.isImage());
        CHECK(vm.hasVisualPreview());
        CHECK(vm.fileKind() == "image");
        CHECK(vm.formatBadge() == "PNG");
        CHECK(vm.oldImageWidth() == 32);
        CHECK(vm.oldImageHeight() == 32);
        CHECK(vm.newImageWidth() == 32);
        CHECK(vm.newImageHeight() == 32);
        // Quarter of 32x32 image changed (25%)
        CHECK(std::abs(vm.imageDiffPercent() - 25.0) < 0.5);
        CHECK(vm.oldImageUrl().startsWith("image://diffpreview/"));
        CHECK(vm.newImageUrl().startsWith("image://diffpreview/"));
        CHECK(vm.diffImageUrl().startsWith("image://diffpreview/"));

        gf::desktop::DiffImageProvider provider;
        QSize sz;
        const QString oldId = vm.oldImageUrl().mid(QStringLiteral("image://diffpreview/").size());
        const QString diffId = vm.diffImageUrl().mid(QStringLiteral("image://diffpreview/").size());
        CHECK(provider.requestImage(oldId, &sz, QSize()).size() == QSize(32, 32));
        CHECK(provider.requestImage(diffId, &sz, QSize()).size() == QSize(32, 32));
    }

    SECTION("Switching repeatedly between image files produces unique monotonic image URLs")
    {
        MockBlobGitOps mockOps;
        mockOps.diffToReturn.isBinary = true;
        mockOps.diffToReturn.isNewFile = true;

        const std::string pngA = makeTestPngBytes(64, 64, QColor(255, 0, 0, 255), false);
        const std::string pngB = makeTestPngBytes(48, 48, QColor(0, 255, 0, 255), false);

        gf::git::bl::GitDiffService diffService(mockOps);
        DiffViewModel vm(diffService);
        gf::desktop::DiffImageProvider provider;
        const QString repo = QString::fromStdString(std::filesystem::temp_directory_path().string());

        mockOps.diffToReturn.oldPath = "icons/a.png";
        mockOps.diffToReturn.newPath = "icons/a.png";
        mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = pngA, .totalSize = pngA.size()};
        REQUIRE(vm.loadDiff(repo, QStringLiteral("icons/a.png"), QStringLiteral("untracked")));
        REQUIRE(vm.waitForIdle());
        const QString urlA1 = vm.newImageUrl();
        CHECK(vm.newImageWidth() == 64);

        mockOps.diffToReturn.oldPath = "icons/b.png";
        mockOps.diffToReturn.newPath = "icons/b.png";
        mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = pngB, .totalSize = pngB.size()};
        REQUIRE(vm.loadDiff(repo, QStringLiteral("icons/b.png"), QStringLiteral("untracked")));
        REQUIRE(vm.waitForIdle());
        const QString urlB = vm.newImageUrl();
        CHECK(vm.newImageWidth() == 48);
        CHECK(urlB != urlA1);

        QSize sz;
        const QImage imgB = provider.requestImage(urlB.mid(QStringLiteral("image://diffpreview/").size()), &sz, QSize());
        REQUIRE(imgB.size() == QSize(48, 48));
        CHECK(imgB.pixelColor(0, 0).green() == 255);

        // Switching back to a.png must also produce a brand-new URL
        mockOps.diffToReturn.oldPath = "icons/a.png";
        mockOps.diffToReturn.newPath = "icons/a.png";
        mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = pngA, .totalSize = pngA.size()};
        REQUIRE(vm.loadDiff(repo, QStringLiteral("icons/a.png"), QStringLiteral("untracked")));
        REQUIRE(vm.waitForIdle());
        const QString urlA2 = vm.newImageUrl();
        CHECK(urlA2 != urlB);
        CHECK(urlA2 != urlA1);
        const QImage imgA2 = provider.requestImage(urlA2.mid(QStringLiteral("image://diffpreview/").size()), &sz, QSize());
        REQUIRE(imgA2.size() == QSize(64, 64));
        CHECK(imgA2.pixelColor(0, 0).red() == 255);
    }

    SECTION("ZIP archive diff classifies added, removed, modified, and unchanged entries")
    {
        const std::string oldZip = makeTestZipBytes({
            {"keep.txt", "same"},
            {"edit.txt", "before"},
            {"gone.txt", "removed"}
        });
        const std::string newZip = makeTestZipBytes({
            {"keep.txt", "same"},
            {"edit.txt", "after-updated"},
            {"added.txt", "hello"}
        });

        const auto insp = gf::desktop::DiffFileInspector::inspect(
            "bundle.zip",
            gf::git::bo::FileBlob{.bytes = oldZip, .totalSize = oldZip.size()},
            gf::git::bo::FileBlob{.bytes = newZip, .totalSize = newZip.size()});

        REQUIRE(insp.valid);
        CHECK(insp.fileKind == "archive");
        CHECK(insp.formatBadge == "ZIP");
        CHECK(insp.archiveAddedCount == 1);
        CHECK(insp.archiveRemovedCount == 1);
        CHECK(insp.archiveModifiedCount == 1);
        CHECK(insp.archiveUnchangedCount == 1);
        CHECK(insp.archiveEntries.size() == 4);
    }

    SECTION("Generic binary, PDF, and Hex diff detect metadata and changed byte rows")
    {
        const std::string oldPdf = "%PDF-1.5\n1 0 obj << /Type /Page >> endobj\n<< /Title (Old Doc) >>";
        const std::string newPdf = "%PDF-1.7\n1 0 obj << /Type /Page >> endobj\n2 0 obj << /Type /Page >> endobj\n<< /Title (New Doc) >>";

        const auto insp = gf::desktop::DiffFileInspector::inspect(
            "docs/spec.pdf",
            gf::git::bo::FileBlob{.bytes = oldPdf, .totalSize = oldPdf.size()},
            gf::git::bo::FileBlob{.bytes = newPdf, .totalSize = newPdf.size()});

        REQUIRE(insp.valid);
        CHECK(insp.fileKind == "pdf");
        CHECK(insp.formatBadge == "PDF");
        CHECK_FALSE(insp.oldSha256.isEmpty());
        CHECK_FALSE(insp.newSha256.isEmpty());
        CHECK(insp.oldSha256 != insp.newSha256);
        CHECK(insp.hexChangedRows > 0);
        CHECK_FALSE(insp.hexRows.isEmpty());
        CHECK_FALSE(insp.metadataRows.isEmpty());
    }
}


TEST_CASE("Only passive document formats are opened with the system application", "[viewmodel][diff][security]")
{
    ensureQtApp(); // loadDiff finishes through the event loop: do not rely on an earlier test creating the app
    using gf::desktop::services::isSafeToOpenExternally;

    for (const char* ok : {"a/b/photo.PNG", "doc.pdf", "notes.md", "deck.pptx", "song.mp3", "font.woff2", "x.zip",
                           R"(C:\repo\img.jpeg)"})
    {
        INFO(ok);
        CHECK(isSafeToOpenExternally(ok));
    }
    // Executables, scripts, shortcuts, runnable archives, active documents (including SVG which browsers execute), no or odd extension
    for (const char* bad : {"setup.exe", "run.bat", "run.cmd", "x.ps1", "x.vbs", "x.js", "x.wsf", "x.hta", "x.lnk",
                            "x.url", "x.scr", "x.msi", "x.jar", "x.apk", "x.reg", "x.cpl", "x.chm", "page.html",
                            "vector.svg", "icon.svgz", "ICON.SVG",
                            "macro.docm", "legacy.xls", "x.sh", "x.py", "x.appref-ms", "Makefile", "run.exe.",
                            "run.exe ", "x.png:evil.exe", "dir.png/run.exe", ""})
    {
        INFO(bad);
        CHECK_FALSE(isSafeToOpenExternally(bad));
    }

    MockBlobGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel vm(diffService);
    mockOps.diffToReturn.oldPath = "tools/setup.exe";
    mockOps.diffToReturn.newPath = "tools/setup.exe";
    mockOps.diffToReturn.isBinary = true;
    REQUIRE(vm.loadDiff(QString::fromStdString(std::filesystem::temp_directory_path().string()),
                        QStringLiteral("tools/setup.exe"), QStringLiteral("unstaged")));
    REQUIRE(vm.waitForIdle());
    CHECK_FALSE(vm.canOpenExternally());
}

#include "core/shared/repo_path_safety.hpp"
#include <QProcess>

TEST_CASE("resolvePathInsideRepo enforces containment and symlink policies", "[unit][security][path]")
{
    namespace fs = std::filesystem;
    using gf::core::RepoSymlinkPolicy;
    using gf::core::resolvePathInsideRepo;

    const fs::path base = fs::temp_directory_path() / "gf-repo-path-safety-test";
    std::error_code ec;
    fs::remove_all(base, ec);
    const fs::path repo = base / "repo";
    REQUIRE(fs::create_directories(repo / "src", ec));
    {
        std::ofstream(repo / "src" / "a.txt") << "ok";
        std::ofstream(base / "outside.txt") << "secret";
    }

    CHECK(resolvePathInsideRepo(repo, "src/a.txt").has_value());
    CHECK_FALSE(resolvePathInsideRepo(repo, "").has_value());
    CHECK_FALSE(resolvePathInsideRepo(repo, ".").has_value());
    CHECK_FALSE(resolvePathInsideRepo(repo, "../outside.txt").has_value());
    CHECK_FALSE(resolvePathInsideRepo(repo, "src/../../outside.txt").has_value());
    CHECK_FALSE(resolvePathInsideRepo(repo, base.string() + "/outside.txt").has_value());

    std::error_code symEc;
    fs::create_directory_symlink(repo / "src", repo / "link_to_src", symEc);
    if (!symEc)
    {
        // AllowFinalLexical keeps the link lexical (never dereferencing into repo/src)
        auto lex = resolvePathInsideRepo(repo, "link_to_src", RepoSymlinkPolicy::AllowFinalLexical);
        REQUIRE(lex.has_value());
        CHECK(lex->filename() == "link_to_src");

        // RejectAll refuses any symlink
        CHECK_FALSE(resolvePathInsideRepo(repo, "link_to_src", RepoSymlinkPolicy::RejectAll).has_value());
        // Intermediate symlink rejected under AllowFinalLexical
        CHECK_FALSE(resolvePathInsideRepo(repo, "link_to_src/a.txt", RepoSymlinkPolicy::AllowFinalLexical).has_value());
    }

    std::error_code dangEc;
    fs::create_symlink(base / "nonexistent_outside.txt", repo / "dangling_out", dangEc);
    if (!dangEc)
    {
        CHECK_FALSE(resolvePathInsideRepo(repo, "dangling_out", RepoSymlinkPolicy::RejectAll).has_value());
        CHECK_FALSE(resolvePathInsideRepo(repo, "dangling_out", RepoSymlinkPolicy::MustResolveInside).has_value());
    }

#ifdef _WIN32
    // CRIT-09: Windows NTFS directory junctions (mklink /J works without admin privileges)
    {
        const fs::path outsideDir = base / "outside_dir";
        REQUIRE(fs::create_directories(outsideDir, ec));
        std::ofstream(outsideDir / "secret.txt") << "outside";

        const fs::path juncInside = repo / "junc_to_src";
        const fs::path juncOutside = repo / "junc_to_outside";
        const QString cmdInside = QStringLiteral("mklink /J \"%1\" \"%2\"")
            .arg(QString::fromStdWString(juncInside.wstring()), QString::fromStdWString((repo / "src").wstring()));
        const QString cmdOutside = QStringLiteral("mklink /J \"%1\" \"%2\"")
            .arg(QString::fromStdWString(juncOutside.wstring()), QString::fromStdWString(outsideDir.wstring()));

        if (QProcess::execute(QStringLiteral("cmd.exe"), {QStringLiteral("/c"), cmdInside}) == 0)
        {
            CHECK(gf::core::isSymlinkOrJunction(fs::symlink_status(juncInside, ec)));
            auto lex = resolvePathInsideRepo(repo, "junc_to_src", RepoSymlinkPolicy::AllowFinalLexical);
            REQUIRE(lex.has_value());
            CHECK(lex->filename() == "junc_to_src");
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_src/a.txt", RepoSymlinkPolicy::AllowFinalLexical).has_value());
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_src", RepoSymlinkPolicy::RejectAll).has_value());
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_src/new.txt", RepoSymlinkPolicy::RejectAll).has_value());
            fs::remove(juncInside, ec);
        }
        if (QProcess::execute(QStringLiteral("cmd.exe"), {QStringLiteral("/c"), cmdOutside}) == 0)
        {
            CHECK(gf::core::isSymlinkOrJunction(fs::symlink_status(juncOutside, ec)));
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_outside", RepoSymlinkPolicy::MustResolveInside).has_value());
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_outside/secret.txt", RepoSymlinkPolicy::MustResolveInside).has_value());
            CHECK_FALSE(resolvePathInsideRepo(repo, "junc_to_outside/new.txt", RepoSymlinkPolicy::RejectAll).has_value());
            fs::remove(juncOutside, ec);
        }
    }
#endif

    fs::remove_all(base, ec);
}

TEST_CASE("Rich preview creates only the view on screen", "[viewmodel][diff][qml]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    MockBlobGitOps mockOps;
    mockOps.diffToReturn.oldPath = "assets/banner.png";
    mockOps.diffToReturn.newPath = "assets/banner.png";
    mockOps.diffToReturn.isBinary = true;
    const std::string oldPng = makeTestPngBytes(16, 16, QColor(15, 23, 42, 255), false);
    const std::string newPng = makeTestPngBytes(16, 16, QColor(15, 23, 42, 255), true);
    mockOps.blobsByRev[":0"] = gf::git::bo::FileBlob{.bytes = oldPng, .totalSize = oldPng.size()};
    mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = newPng, .totalSize = newPng.size()};
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel vm(diffService);
    REQUIRE(vm.loadDiff(QString::fromStdString(std::filesystem::temp_directory_path().string()),
                        QStringLiteral("assets/banner.png"), QStringLiteral("unstaged")));
    REQUIRE(vm.waitForIdle());

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testDiff"), &vm);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";
    QQmlComponent component(&engine);
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 900; height: 600; visible: true
    V.RichFilePreviewView { objectName: "preview"; anchors.fill: parent; diffViewer: testDiff } })")
                          .arg(QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString())
                          .toUtf8(), QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* preview = window->findChild<QObject*>(QStringLiteral("preview"));
    REQUIRE(preview != nullptr);

    const auto countViews = [&](const char* typePrefix)
    {
        int n = 0;
        for (auto* obj : preview->findChildren<QObject*>())
        {
            if (QString::fromLatin1(obj->metaObject()->className()).startsWith(QLatin1String(typePrefix))) ++n;
        }
        return n;
    };
    QTest::qWait(50);
    CHECK(countViews("ImageDiffPreview") == 1);
    CHECK(countViews("HexDiffView") == 0);
    CHECK(countViews("ArchiveDiffView") == 0);

    preview->setProperty("activeTab", QStringLiteral("hex"));
    QTest::qWait(50);
    CHECK(countViews("ImageDiffPreview") == 0); // released while the hex dump is shown
    CHECK(countViews("HexDiffView") == 1);
}

TEST_CASE("Markdown preview builds only the subtree of each block kind", "[viewmodel][diff][qml][perf]")
{
    ensureQtApp();
    QQuickStyle::setStyle(QStringLiteral("Basic"));
    const std::string md =
        "# Title\n\nA paragraph with **bold** and `code`.\n\n```cpp\nint main() { return 0; }\n```\n\n"
        "> A quote\n\n- item one\n- item two\n\n| a | b |\n|---|---|\n| 1 | 2 |\n\n---\n\nEnd paragraph.\n";
    const auto mdRepo = std::filesystem::temp_directory_path() / "gf_md_probe";
    std::filesystem::create_directories(mdRepo);
    { std::ofstream(mdRepo / "README.md", std::ios::binary) << md; }
    MockBlobGitOps mockOps;
    mockOps.diffToReturn.oldPath = "README.md";
    mockOps.diffToReturn.newPath = "README.md";
    {
        gf::git::bo::DiffHunk h;
        h.oldStartLine = 0; h.oldCount = 0; h.newStartLine = 1;
        int n = 0;
        std::size_t pos = 0;
        while (pos < md.size())
        {
            const auto nl = md.find('\n', pos);
            const auto line = md.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos);
            h.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = ++n, .content = line});
            pos = nl == std::string::npos ? md.size() : nl + 1;
        }
        h.newCount = n;
        mockOps.diffToReturn.hunks.push_back(h);
    }
    mockOps.blobsByRev["WORKTREE"] = gf::git::bo::FileBlob{.bytes = md, .totalSize = md.size()};
    mockOps.blobsByRev[":0"] = gf::git::bo::FileBlob{.bytes = md, .totalSize = md.size()};
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel vm(diffService);
    vm.setDefaultMarkdownRendered(true);
    REQUIRE(vm.loadDiff(QString::fromStdString(mdRepo.string()),
                        QStringLiteral("README.md"), QStringLiteral("unstaged")));
    REQUIRE(vm.waitForIdle());
    vm.setMarkdownRendered(true);
    QTest::qWait(100);
    REQUIRE(vm.markdownBlocks().size() == 9); // heading, paragraph, code, quote, 2 list items, table, rule, paragraph

    QQmlEngine engine;
    engine.rootContext()->setContextProperty(QStringLiteral("testDiff"), &vm);
    const auto views = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()
        / "src" / "desktop" / "ui" / "qml" / "views";
    QQmlComponent component(&engine);
    component.setData(QStringLiteral(R"(import QtQuick
import QtQuick.Window
import "%1" as V
Window { width: 900; height: 900; visible: true; color: "#080B10"
    V.MarkdownPreviewView { objectName: "md"; anchors.fill: parent; diffViewer: testDiff } })")
                          .arg(QUrl::fromLocalFile(QString::fromStdString(views.generic_string())).toString())
                          .toUtf8(), QUrl());
    INFO(component.errorString().toStdString());
    std::unique_ptr<QObject> window(component.create());
    REQUIRE(window != nullptr);
    auto* quickWindow = qobject_cast<QQuickWindow*>(window.get());
    REQUIRE(QTest::qWaitForWindowExposed(quickWindow));
    QTest::qWait(300);
    int items = 0;
    int richTexts = 0;
    std::function<void(QQuickItem*)> walk = [&](QQuickItem* it)
    {
        ++items;
        if (it->property("textFormat").isValid() && it->property("textFormat").toInt() == Qt::RichText) ++richTexts;
        for (auto* c : it->childItems()) walk(c);
    };
    walk(quickWindow->contentItem());
    // Every block used to build the subtrees of all nine kinds (49 rich text documents and 659 items for
    // this document); now only its own (11 and 309, same rendering)
    INFO("items " << items << ", rich texts " << richTexts);
    CHECK(richTexts <= 15);
    CHECK(items <= 400);
}
