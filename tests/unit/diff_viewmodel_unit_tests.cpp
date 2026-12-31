#include "support/viewmodel_test_prelude.hpp"
#include "support/mock_full_git_ops.hpp"


// ---------------------------------------------------------------------------------------------
// DiffViewModel: highlighting cost on the GUI thread
// ---------------------------------------------------------------------------------------------

namespace
{
    gf::git::bo::FileDiff makeLargeCppDiff(int hunks, int linesPerHunk)
    {
        gf::git::bo::FileDiff diff;
        diff.oldPath = diff.newPath = "src/big_file.cpp";
        int oldLine = 1;
        int newLine = 1;
        for (int h = 0; h < hunks; ++h)
        {
            gf::git::bo::DiffHunk hunk;
            hunk.oldStartLine = oldLine;
            hunk.newStartLine = newLine;
            hunk.header = "@@ -" + std::to_string(oldLine) + " +" + std::to_string(newLine) + " @@";
            for (int i = 0; i < linesPerHunk; ++i)
            {
                gf::git::bo::DiffLine line;
                const int k = i % 3;
                line.kind = k == 0 ? gf::git::bo::DiffLineKind::Context
                                   : (k == 1 ? gf::git::bo::DiffLineKind::Deletion : gf::git::bo::DiffLineKind::Addition);
                line.content = "    for (const auto& item : items) { if (item.value > " + std::to_string(i) +
                               ") { result.push_back(std::string(\"value\") + item.name); } } // comment";
                if (line.kind != gf::git::bo::DiffLineKind::Addition) line.oldLineNumber = oldLine++;
                if (line.kind != gf::git::bo::DiffLineKind::Deletion) line.newLineNumber = newLine++;
                if (line.kind == gf::git::bo::DiffLineKind::Addition) ++diff.additionsCount;
                if (line.kind == gf::git::bo::DiffLineKind::Deletion) ++diff.deletionsCount;
                hunk.lines.push_back(std::move(line));
            }
            diff.hunks.push_back(std::move(hunk));
        }
        return diff;
    }
} // namespace


TEST_CASE (
"DiffViewModel - View mode switching and property invariants"
,
"[desktop][viewmodels]"
)
 {
    ensureQtApp(); // loadDiff finishes through the event loop: do not rely on an earlier test creating the app
    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);

    DiffViewModel diffVm(diffService);

    CHECK(diffVm.viewMode() == "split");
    CHECK(diffVm.isEmpty());
    CHECK_FALSE(diffVm.isBinary());
    CHECK(diffVm.splitModel()->rowCount() == 0);
    CHECK(diffVm.hunksModel()->rowCount() == 0);
    CHECK(diffVm.blameModel()->rowCount() == 0);

    QSignalSpy modeSpy(&diffVm, &DiffViewModel::viewModeChanged);

    // Switch to inline
    diffVm.setViewMode("inline");
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.viewMode() == "inline");
    CHECK(modeSpy.count() == 1);

    // Redundant switch should not re-emit
    diffVm.setViewMode("inline");
    REQUIRE(diffVm.waitForIdle());
    CHECK(modeSpy.count() == 1);

    // Switch to hunk
    diffVm.setViewMode("hunk");
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.viewMode() == "hunk");
    CHECK(modeSpy.count() == 2);

    // Switch to blame
    diffVm.setViewMode("blame");
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.viewMode() == "blame");
    CHECK(modeSpy.count() == 3);

    // Switch back to split
    diffVm.setViewMode("split");
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.viewMode() == "split");
    CHECK(modeSpy.count() == 4);

    CHECK(diffVm.maxLineLength() == 0);

    // Test maxLineLength calculation on diff load (with tab expansion)
    gf::git::bo::DiffHunk hunk;
    hunk.header = "@@ -1,3 +1,3 @@";
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .content = "short line"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .content = "this is a much longer line with 48 characters..."});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .content = "\t\tabc"}); // 4 + 4 + 3 = 11 chars
    mockOps.diffToReturn.hunks = {hunk};
    mockOps.diffToReturn.newPath = "test.txt";
    mockOps.diffToReturn.oldPath = "test.txt";

    CHECK(diffVm.loadDiff(QString::fromStdString(std::filesystem::temp_directory_path().string()), "test.txt", "unstaged"));
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.maxLineLength() == 48);

    diffVm.clear();
    CHECK(diffVm.maxLineLength() == 0);
}

TEST_CASE("DiffViewModel - Overview scrollbar markers for split, inline, and hunk modes", "[desktop][viewmodels]")
{
    ensureQtApp();
    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);

    CHECK(diffVm.splitOverviewMarkers().isEmpty());
    CHECK(diffVm.inlineOverviewMarkers().isEmpty());
    CHECK(diffVm.hunkOverviewMarkers().isEmpty());

    const QString repoPath = QString::fromStdString(std::filesystem::temp_directory_path().string());

    // 1. Mixed modification: header (28) + 2 context (40) + 2 deletions + 3 additions (split: 60, inline: 100) + 2 context (40)
    gf::git::bo::DiffHunk hunk;
    hunk.header = "@@ -1,6 +1,7 @@";
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "c1"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 2, .newLineNumber = 2, .content = "c2"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 3, .content = "d1"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 4, .content = "d2"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 3, .content = "a1"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 4, .content = "a2"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 5, .content = "a3"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 5, .newLineNumber = 6, .content = "c3"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 6, .newLineNumber = 7, .content = "c4"});

    mockOps.diffToReturn = gf::git::bo::FileDiff{};
    mockOps.diffToReturn.oldPath = "file.cpp";
    mockOps.diffToReturn.newPath = "file.cpp";
    mockOps.diffToReturn.hunks = {hunk};

    REQUIRE(diffVm.loadDiff(repoPath, "file.cpp", "unstaged"));
    REQUIRE(diffVm.waitForIdle());

    // Split mode: total height = 28 + 20*2 + 20*3 + 20*2 = 168
    // Old (deletions): [68/168, 108/168], New (additions): [68/168, 128/168]
    const auto splitMarkers = diffVm.splitOverviewMarkers();
    REQUIRE(splitMarkers.size() == 2);
    const auto splitOld = splitMarkers[0].toMap();
    const auto splitNew = splitMarkers[1].toMap();
    CHECK(splitOld["side"].toString() == "old");
    CHECK(splitOld["start"].toDouble() > 0.39);
    CHECK(splitOld["start"].toDouble() < 0.42);
    CHECK(splitOld["end"].toDouble() > 0.63);
    CHECK(splitOld["end"].toDouble() < 0.66);
    CHECK(splitNew["side"].toString() == "new");
    CHECK(splitNew["start"].toDouble() > 0.39);
    CHECK(splitNew["end"].toDouble() > 0.75);
    CHECK(splitNew["end"].toDouble() < 0.78);

    // Inline mode: deletions come before additions (merged separately)
    const auto inlineMarkers = diffVm.inlineOverviewMarkers();
    REQUIRE(inlineMarkers.size() == 2);
    const auto inlineOld = inlineMarkers[0].toMap();
    const auto inlineNew = inlineMarkers[1].toMap();
    CHECK(inlineOld["side"].toString() == "old");
    CHECK(inlineNew["side"].toString() == "new");
    CHECK(inlineOld["end"].toDouble() <= inlineNew["start"].toDouble() + 1e-6);

    // Hunk mode: contiguous deletions and contiguous additions each merge across the 4px card spacing
    const auto hunkMarkers = diffVm.hunkOverviewMarkers();
    REQUIRE(hunkMarkers.size() == 2);
    CHECK(hunkMarkers[0].toMap()["side"].toString() == "old");
    CHECK(hunkMarkers[1].toMap()["side"].toString() == "new");

    // 2. New file (only additions -> only "new" side markers)
    gf::git::bo::DiffHunk newHunk;
    newHunk.header = "@@ -0,0 +1,2 @@";
    newHunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 1, .content = "n1"});
    newHunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "n2"});
    mockOps.diffToReturn = gf::git::bo::FileDiff{};
    mockOps.diffToReturn.newPath = "added.cpp";
    mockOps.diffToReturn.isNewFile = true;
    mockOps.diffToReturn.hunks = {newHunk};

    REQUIRE(diffVm.loadDiff(repoPath, "added.cpp", "unstaged"));
    REQUIRE(diffVm.waitForIdle());
    REQUIRE(diffVm.splitOverviewMarkers().size() == 1);
    CHECK(diffVm.splitOverviewMarkers()[0].toMap()["side"].toString() == "new");
    REQUIRE(diffVm.inlineOverviewMarkers().size() == 1);
    CHECK(diffVm.inlineOverviewMarkers()[0].toMap()["side"].toString() == "new");

    // 3. Deleted file (only deletions -> only "old" side markers)
    gf::git::bo::DiffHunk delHunk;
    delHunk.header = "@@ -1,2 +0,0 @@";
    delHunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 1, .content = "o1"});
    delHunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 2, .content = "o2"});
    mockOps.diffToReturn = gf::git::bo::FileDiff{};
    mockOps.diffToReturn.oldPath = "removed.cpp";
    mockOps.diffToReturn.isDeletedFile = true;
    mockOps.diffToReturn.hunks = {delHunk};

    REQUIRE(diffVm.loadDiff(repoPath, "removed.cpp", "unstaged"));
    REQUIRE(diffVm.waitForIdle());
    REQUIRE(diffVm.splitOverviewMarkers().size() == 1);
    CHECK(diffVm.splitOverviewMarkers()[0].toMap()["side"].toString() == "old");
    REQUIRE(diffVm.inlineOverviewMarkers().size() == 1);
    CHECK(diffVm.inlineOverviewMarkers()[0].toMap()["side"].toString() == "old");

    // 4. Clear resets all overview marker lists
    diffVm.clear();
    CHECK(diffVm.splitOverviewMarkers().isEmpty());
    CHECK(diffVm.inlineOverviewMarkers().isEmpty());
    CHECK(diffVm.hunkOverviewMarkers().isEmpty());
}

TEST_CASE("DiffViewModel - extractSelectedText across inline, split, hunk, and blame", "[desktop][viewmodels]")
{
    ensureQtApp();
    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);

    const QString repoPath = QString::fromStdString(std::filesystem::temp_directory_path().string());

    gf::git::bo::DiffHunk hunk1;
    hunk1.header = "@@ -1,3 +1,4 @@";
    hunk1.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "int main() {"});
    hunk1.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 2, .content = "\tint oldVal = 1;"});
    hunk1.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "\tint newVal = 2;"});
    hunk1.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 3, .content = "\treturn newVal;"});
    hunk1.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 3, .newLineNumber = 4, .content = "}"});

    mockOps.diffToReturn = gf::git::bo::FileDiff{};
    mockOps.diffToReturn.oldPath = "main.cpp";
    mockOps.diffToReturn.newPath = "main.cpp";
    mockOps.diffToReturn.hunks = {hunk1};

    mockOps.blameToReturn = {
        gf::git::bo::BlameLine{.commitSha = "1111111", .shortSha = "1111111", .author = "Alice", .authorEmail = "a@b.c", .date = "2026-11-18", .lineNumber = 1, .content = "int main() {"},
        gf::git::bo::BlameLine{.commitSha = "1111111", .shortSha = "1111111", .author = "Alice", .authorEmail = "a@b.c", .date = "2026-11-18", .lineNumber = 2, .content = "\treturn 2;"}
    };

    REQUIRE(diffVm.loadDiff(repoPath, "main.cpp", "unstaged"));
    REQUIRE(diffVm.waitForIdle());

    // Inline: row 0 = header, row 1 = context, row 2 = deletion ("\tint oldVal = 1;" -> "    int oldVal = 1;")
    CHECK(diffVm.extractSelectedText("inline", 2, 4, 2, 14).toStdString() == "int oldVal");
    // Multi-line inline including header row 0 skips header cleanly
    CHECK(diffVm.extractSelectedText("inline", 0, 0, 3, 19).toStdString() == "int main() {\n    int oldVal = 1;\n    int newVal = 2;");
    // Reversed inline selection works identically
    CHECK(diffVm.extractSelectedText("inline", 3, 19, 1, 0).toStdString() == "int main() {\n    int oldVal = 1;\n    int newVal = 2;");

    // Split: row 0 = header, row 1 = context, row 2 = (del/add), row 3 = (empty/add), row 4 = context
    CHECK(diffVm.extractSelectedText("split-right", 2, 4, 3, 18).toStdString() == "int newVal = 2;\n    return newVal;");
    // Split-left across row 3 (empty filler on left) skips the empty filler row
    CHECK(diffVm.extractSelectedText("split-left", 1, 0, 4, 1).toStdString() == "int main() {\n    int oldVal = 1;\n}");

    // Hunk: index 0..4 inside hunk 0
    CHECK(diffVm.extractSelectedText("hunk", 2, 4, 3, 18, 0).toStdString() == "int newVal = 2;\n    return newVal;");

    // Blame
    REQUIRE(diffVm.loadBlame(repoPath, "", "main.cpp"));
    REQUIRE(diffVm.waitForIdle());
    CHECK(diffVm.extractSelectedText("blame", 0, 4, 1, 11).toStdString() == "main() {\n    return ");
}

TEST_CASE (
"DiffViewModel applies a large diff without blocking the GUI thread"
,
"[viewmodel][diff][async][perf]"
)
 {
    ensureQtApp();
    MockFullGitOps mockOps;
    mockOps.diffToReturn = makeLargeCppDiff(50, 100); // 5000 lines, the render cap
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);

    // GUI-thread time from the moment the result is delivered to diffLoaded
    QElapsedTimer applyTimer;
    qint64 applyMs = -1;
    QObject::connect(&diffVm, &DiffViewModel::isLoadingChanged, &diffVm, [&]()
    {
        if (!diffVm.isLoading()) applyTimer.start();
    });
    QObject::connect(&diffVm, &DiffViewModel::diffLoaded, &diffVm, [&]() { applyMs = applyTimer.elapsed(); });

    const auto repo = std::filesystem::temp_directory_path() / "gf-diff-perf";
    std::filesystem::create_directories(repo);
    REQUIRE(diffVm.loadCommitFileDiff(QString::fromStdString(repo.string()), "abc123", "src/big_file.cpp"));
    REQUIRE(diffVm.waitForIdle());
    REQUIRE(applyMs >= 0);
    WARN("GUI-thread apply of a 5000-line diff: " << applyMs << " ms");
    CHECK(applyMs < 25); // highlighting and row building ran on the worker (~40 ms when inline)

    auto* model = diffVm.linesModel();
    auto* splitModel = diffVm.splitModel();
    auto* hunkModel = diffVm.hunksModel();
    CHECK(hunkModel->hunkCount() == 50);
    CHECK(hunkModel->rowCount() == 5100); // 50 headers + 5000 lines + 50 footers
    CHECK(splitModel->rowCount() > 50);
    CHECK(model->rowCount() == 5050); // 50 headers + 5000 lines
    CHECK(model->data(model->index(0, 0), DiffLineListModel::LineKindRole).toString() == "header");

    // Inline, split, and hunk views share the same on-demand highlighted text (both Rich HTML and StyledText)
    const auto inlineRich = model->data(model->index(1, 0), DiffLineListModel::RichContentRole).toString();
    const auto inlineStyled = model->data(model->index(1, 0), DiffLineListModel::StyledContentRole).toString();
    CHECK(inlineRich.contains("<span"));
    CHECK(inlineStyled.contains("<font color="));
    CHECK(hunkModel->data(hunkModel->index(0, 0), HunkDiffListModel::RowTypeRole).toString() == "cardHeader");
    CHECK(hunkModel->data(hunkModel->index(1, 0), HunkDiffListModel::RichContentRole).toString() == inlineRich);
    CHECK(hunkModel->data(hunkModel->index(1, 0), HunkDiffListModel::StyledContentRole).toString() == inlineStyled);
    CHECK(splitModel->data(splitModel->index(1, 0), SplitDiffListModel::LeftRichContentRole).toString() == inlineRich);
    CHECK(splitModel->data(splitModel->index(1, 0), SplitDiffListModel::LeftStyledContentRole).toString() == inlineStyled);
    CHECK(diffVm.maxLineLength() > 50);

    SECTION("reloading an unchanged diff keeps the current view") {
        QSignalSpy loadedSpy(&diffVm, &DiffViewModel::diffLoaded);
        REQUIRE(diffVm.loadCommitFileDiff(QString::fromStdString(repo.string()), "abc123", "src/big_file.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(loadedSpy.count() == 0);
        CHECK(model->rowCount() == 5050);
    }

    SECTION("a changed diff of the same file is rebuilt") {
        QSignalSpy loadedSpy(&diffVm, &DiffViewModel::diffLoaded);
        mockOps.diffToReturn = makeLargeCppDiff(2, 10);
        REQUIRE(diffVm.loadCommitFileDiff(QString::fromStdString(repo.string()), "abc123", "src/big_file.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(loadedSpy.count() == 1);
        CHECK(model->rowCount() == 22);
        CHECK(hunkModel->hunkCount() == 2);
        CHECK(hunkModel->rowCount() == 24); // 2 headers + 20 lines + 2 footers
    }

    SECTION("diffs over the render cap are truncated in every view") {
        mockOps.diffToReturn = makeLargeCppDiff(60, 100); // 6000 lines
        REQUIRE(diffVm.loadCommitFileDiff(QString::fromStdString(repo.string()), "abc123", "src/big_file.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isTruncated());
        CHECK(diffVm.totalDiffLines() == 6000);
        CHECK(hunkModel->hunkCount() == 50);
        CHECK(model->rowCount() == 5051); // + truncation notice
        const auto notice = model->data(model->index(5050, 0), DiffLineListModel::ContentRole).toString();
        CHECK(notice.contains("truncated"));
        const int lastSplitRow = splitModel->rowCount() - 1;
        CHECK(splitModel->data(splitModel->index(lastSplitRow, 0), SplitDiffListModel::HunkHeaderRole).toString().contains("truncated"));
        const int lastHunkRow = hunkModel->rowCount() - 1;
        CHECK(hunkModel->data(hunkModel->index(lastHunkRow, 0), HunkDiffListModel::HeaderTextRole).toString().contains("truncated"));
    }

    SECTION("custom and unlimited maxDiffLines control truncation dynamically") {
        mockOps.diffToReturn = makeLargeCppDiff(60, 100); // 6000 lines
        diffVm.setMaxDiffLines(200);
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.maxDiffLines() == 200);
        CHECK(diffVm.isTruncated());
        CHECK(model->rowCount() == 203); // 2 headers + 200 lines + truncation notice

        // Unlimited (0) loads all 6000 lines without truncation
        diffVm.setMaxDiffLines(0);
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.maxDiffLines() == 0);
        CHECK_FALSE(diffVm.isTruncated());
        CHECK(model->rowCount() == 6060); // 60 headers + 6000 lines
        CHECK(hunkModel->hunkCount() == 60);
    }

    SECTION("blame uses virtualized BlameLineListModel and releases memory when leaving blame mode") {
        mockOps.blameToReturn.clear();
        mockOps.blameToReturn.reserve(250);
        for (int i = 0; i < 250; ++i)
        {
            mockOps.blameToReturn.push_back(gf::git::bo::BlameLine{
                .commitSha = (i % 2 == 0) ? "aaaa1111bbbb2222" : "cccc3333dddd4444",
                .shortSha = (i % 2 == 0) ? "aaaa111" : "cccc333",
                .author = (i % 2 == 0) ? "Alice" : "Bob",
                .authorEmail = (i % 2 == 0) ? "alice@example.com" : "bob@example.com",
                .date = "2026-01-01",
                .lineNumber = i + 1,
                .content = "int value_" + std::to_string(i) + " = 42;"
            });
        }
        diffVm.setViewMode("blame");
        REQUIRE(diffVm.waitForIdle());
        auto* blameModel = diffVm.blameModel();
        REQUIRE(blameModel->rowCount() == 250);
        CHECK(blameModel->data(blameModel->index(0, 0), BlameLineListModel::AuthorRole).toString() == "Alice");
        CHECK(blameModel->data(blameModel->index(1, 0), BlameLineListModel::AuthorRole).toString() == "Bob");
        CHECK(blameModel->data(blameModel->index(0, 0), BlameLineListModel::StyledContentRole).toString().contains("<font color="));
        CHECK(diffVm.extractSelectedText("blame", 0, 0, 0, 100) == "int value_0 = 42;");

        // Leaving blame mode immediately frees blame rows
        diffVm.setViewMode("split");
        CHECK(blameModel->rowCount() == 0);
    }

    std::error_code ec;
    std::filesystem::remove_all(repo, ec);
}


TEST_CASE("DiffViewModel - selection to line history range, restricted diff and highlight", "[desktop][viewmodels][linehistory]")
{
    ensureQtApp();
    MockFullGitOps mockOps;
    gf::git::bl::GitDiffService diffService(mockOps);
    DiffViewModel diffVm(diffService);
    const QString repoPath = QString::fromStdString(std::filesystem::temp_directory_path().string());

    gf::git::bo::DiffHunk hunk;
    hunk.header = "@@ -1,3 +1,4 @@";
    hunk.oldStartLine = 1;
    hunk.oldCount = 3;
    hunk.newStartLine = 1;
    hunk.newCount = 4;
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 1, .newLineNumber = 1, .content = "a"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Deletion, .oldLineNumber = 2, .content = "old"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 2, .content = "new1"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Addition, .newLineNumber = 3, .content = "new2"});
    hunk.lines.push_back({.kind = gf::git::bo::DiffLineKind::Context, .oldLineNumber = 3, .newLineNumber = 4, .content = "z"});
    mockOps.diffToReturn = gf::git::bo::FileDiff{.oldPath = "old.cpp", .newPath = "main.cpp", .isRenamed = true, .hunks = {hunk}};

    const auto range = [](const QVariantMap& m)
    {
        return m.value("path").toString() + ":" + m.value("startLine").toString() + "-" + m.value("endLine").toString()
            + "@" + m.value("revision").toString();
    };

    SECTION("a commit's diff: new lines from the commit, removed lines from its parent")
    {
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        // Inline rows: 0 header, 1 a, 2 old, 3 new1, 4 new2, 5 z
        CHECK(range(diffVm.selectionLineRange("inline", 2, 4)) == "main.cpp:2-3@abc");
        CHECK(range(diffVm.selectionLineRange("inline", 4, 2)) == "main.cpp:2-3@abc");
        CHECK(range(diffVm.selectionLineRange("inline", 2, 2)) == "old.cpp:2-2@abc^");
        CHECK(range(diffVm.selectionLineRange("split-left", 1, 4)) == "old.cpp:1-3@abc^");
        CHECK(range(diffVm.selectionLineRange("split-right", 2, 3)) == "main.cpp:2-3@abc");
        CHECK(range(diffVm.selectionLineRange("hunk", 2, 3, 0)) == "main.cpp:2-3@abc");
        CHECK(diffVm.selectionLineRange("inline", 0, 0).value("error").toString() == "noHistory"); // header only

        mockOps.blameToReturn = {
            {.commitSha = "1", .shortSha = "1", .lineNumber = 7, .content = "x"},
            {.commitSha = "1", .shortSha = "1", .lineNumber = 8, .content = "y"}};
        REQUIRE(diffVm.loadBlame(repoPath, "abc", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(range(diffVm.selectionLineRange("blame", 0, 1)) == "main.cpp:7-8@abc");
    }

    SECTION("a range diff: removed lines come from the range base")
    {
        REQUIRE(diffVm.loadCommitRangeFileDiff(repoPath, "base", "head", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(range(diffVm.selectionLineRange("inline", 2, 2)) == "old.cpp:2-2@base");
        CHECK(range(diffVm.selectionLineRange("inline", 3, 3)) == "main.cpp:2-2@head");
    }

    SECTION("working tree: index line numbers, uncommitted lines have no history")
    {
        REQUIRE(diffVm.loadDiff(repoPath, "main.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(range(diffVm.selectionLineRange("inline", 1, 4)) == "main.cpp:1-2@INDEX");
        CHECK(diffVm.selectionLineRange("inline", 3, 4).value("error").toString() == "noHistory");

        REQUIRE(diffVm.loadDiff(repoPath, "main.cpp", "staged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(range(diffVm.selectionLineRange("inline", 3, 4)) == "main.cpp:2-3@INDEX");
        CHECK(range(diffVm.selectionLineRange("inline", 2, 2)) == "old.cpp:2-2@HEAD");

        REQUIRE(diffVm.loadDiff(repoPath, "main.cpp", "untracked"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.selectionLineRange("inline", 1, 4).value("error").toString() == "noHistory");
    }

    SECTION("restricted diff: kept by reloads, no context lines asked")
    {
        REQUIRE(diffVm.loadCommitLineRangeDiff(repoPath, "abc", "main.cpp", 10, 20));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isLineRangeDiff());
        CHECK(mockOps.lastLineRangeStart == 10);
        CHECK(mockOps.lastLineRangeEnd == 20);
        CHECK(diffVm.currentRevision() == "abc");

        diffVm.setMaxDiffLines(4000); // reloads the current diff
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.isLineRangeDiff());
        CHECK(mockOps.lineRangeDiffCalls == 2);
        CHECK(mockOps.commitFileDiffCalls == 0);

        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK_FALSE(diffVm.isLineRangeDiff());
    }

    SECTION("highlighted block: first row in every view, cleared with the diff")
    {
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        QSignalSpy spy(&diffVm, &DiffViewModel::highlightRangeChanged);
        CHECK(diffVm.firstHighlightedRow("inline") == -1);
        diffVm.setHighlightRange(3, 4);
        CHECK(spy.count() == 1);
        CHECK(diffVm.highlightStartLine() == 3);
        CHECK(diffVm.firstHighlightedRow("inline") == 4);  // new2
        CHECK(diffVm.firstHighlightedRow("split") == 3);   // row of (filler | new2)
        CHECK(diffVm.firstHighlightedRow("hunk") >= 0);
        diffVm.setHighlightRange(2, 1); // invalid: cleared
        CHECK(diffVm.highlightStartLine() == 0);
        diffVm.setHighlightRange(3, 4);
        diffVm.clear();
        CHECK(diffVm.highlightStartLine() == 0);
        CHECK(diffVm.firstHighlightedRow("inline") == -1);
    }

    SECTION("partial staging selections resolve hunk and line ranges across inline, split, and hunk views")
    {
        // Commit diff: partial staging is disabled
        REQUIRE(diffVm.loadCommitFileDiff(repoPath, "abc", "main.cpp"));
        REQUIRE(diffVm.waitForIdle());
        CHECK_FALSE(diffVm.canPartialStage());
        CHECK(diffVm.currentScope().isEmpty());
        CHECK_FALSE(diffVm.hunkPatchSelectionForRow("inline", 0).value("canApply").toBool());

        // Working-tree unstaged diff: partial staging is enabled
        REQUIRE(diffVm.loadDiff(repoPath, "main.cpp", "unstaged"));
        REQUIRE(diffVm.waitForIdle());
        CHECK(diffVm.canPartialStage());
        CHECK(diffVm.currentScope() == "unstaged");

        // Whole hunk from header row 0 in inline, split, and hunk views
        for (const QString& target : {QStringLiteral("inline"), QStringLiteral("split"), QStringLiteral("hunk")})
        {
            const auto hunkSel = diffVm.hunkPatchSelectionForRow(target, 0);
            CHECK(hunkSel.value("canApply").toBool());
            CHECK(hunkSel.value("count").toInt() == 3); // 1 deletion (old 2) + 2 additions (new 2, 3)
            CHECK(hunkSel.value("oldLineNumbers").toList() == QVariantList{2});
            CHECK(hunkSel.value("newLineNumbers").toList() == QVariantList{2, 3});
        }

        // Single context line (inline row 1): not patchable
        CHECK_FALSE(diffVm.linesPatchSelection("inline", 1, 1).value("canApply").toBool());

        // Single deletion line (inline row 2)
        const auto delOnly = diffVm.linesPatchSelection("inline", 2, 2);
        CHECK(delOnly.value("canApply").toBool());
        CHECK(delOnly.value("oldLineNumbers").toList() == QVariantList{2});
        CHECK(delOnly.value("newLineNumbers").toList().isEmpty());

        // Single addition line on split-right (split row 3 = new2)
        const auto addOnly = diffVm.linesPatchSelection("split-right", 3, 3);
        CHECK(addOnly.value("canApply").toBool());
        CHECK(addOnly.value("oldLineNumbers").toList().isEmpty());
        CHECK(addOnly.value("newLineNumbers").toList() == QVariantList{3});

        // WorkingTreeViewModel delegates stageLines / unstageLines / discardLines
        gf::git::bl::GitWorkingTreeService statusService(mockOps);
        gf::git::bl::GitStagingService stagingService(mockOps);
        WorkingTreeViewModel wtVm(statusService, stagingService);

        REQUIRE(wtVm.stageLines(repoPath, "main.cpp", "unstaged", QVariantList{2}, QVariantList{3}));
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.partialStagingCalls == 1);
        CHECK(mockOps.lastPartialSelection.action == gf::git::bo::PartialStagingAction::Stage);
        CHECK(mockOps.lastPartialSelection.scope == gf::git::bo::DiffScope::Unstaged);
        CHECK(mockOps.lastPartialSelection.oldLineNumbers == std::vector<int>{2});
        CHECK(mockOps.lastPartialSelection.newLineNumbers == std::vector<int>{3});

        REQUIRE(wtVm.unstageLines(repoPath, "main.cpp", QVariantList{}, QVariantList{2}));
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.partialStagingCalls == 2);
        CHECK(mockOps.lastPartialSelection.action == gf::git::bo::PartialStagingAction::Unstage);
        CHECK(mockOps.lastPartialSelection.scope == gf::git::bo::DiffScope::Staged);

        REQUIRE(wtVm.discardLines(repoPath, "main.cpp", "unstaged", QVariantList{2}, QVariantList{}));
        REQUIRE(wtVm.waitForIdle());
        CHECK(mockOps.partialStagingCalls == 3);
        CHECK(mockOps.lastPartialSelection.action == gf::git::bo::PartialStagingAction::Discard);
    }
}
