#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#ifndef Q_MOC_RUN
#include "core/modules/syntax/syntax_highlighter.hpp"
#include "core/modules/git/ports/repository_git_ops.hpp"
#endif
#include "desktop/services/diff_file_inspector.hpp"
#include "desktop/services/serial_git_executor.hpp"
#include "desktop/viewmodels/blame_line_list_model.hpp"
#include "desktop/viewmodels/diff_line_list_model.hpp"
#include "desktop/viewmodels/hunk_diff_list_model.hpp"
#include "desktop/viewmodels/split_diff_list_model.hpp"

namespace gf::git::bl
{
    class GitDiffService;
}

namespace gf::desktop
{
    class DiffViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(DiffLineListModel* linesModel READ linesModel CONSTANT)
        Q_PROPERTY(SplitDiffListModel* splitModel READ splitModel CONSTANT)
        Q_PROPERTY(HunkDiffListModel* hunksModel READ hunksModel CONSTANT)
        Q_PROPERTY(BlameLineListModel* blameModel READ blameModel CONSTANT)
        Q_PROPERTY(QString filePath READ filePath NOTIFY diffLoaded)
        /// The old name of a renamed file (empty otherwise)
        Q_PROPERTY(QString oldPath READ oldPath NOTIFY diffLoaded)
        Q_PROPERTY(QString languageName READ languageName NOTIFY diffLoaded)
        Q_PROPERTY(QString languageIcon READ languageIcon NOTIFY diffLoaded)
        Q_PROPERTY(int additionsCount READ additionsCount NOTIFY diffLoaded)
        Q_PROPERTY(int deletionsCount READ deletionsCount NOTIFY diffLoaded)
        Q_PROPERTY(bool isBinary READ isBinary NOTIFY diffLoaded)
        Q_PROPERTY(bool isNewFile READ isNewFile NOTIFY diffLoaded)
        Q_PROPERTY(bool isDeletedFile READ isDeletedFile NOTIFY diffLoaded)
        Q_PROPERTY(bool isRenamed READ isRenamed NOTIFY diffLoaded)
        Q_PROPERTY(bool isEmpty READ isEmpty NOTIFY diffLoaded)
        Q_PROPERTY(bool isTruncated READ isTruncated NOTIFY diffLoaded)
        Q_PROPERTY(int totalDiffLines READ totalDiffLines NOTIFY diffLoaded)
        Q_PROPERTY(int maxDiffLines READ maxDiffLines WRITE setMaxDiffLines NOTIFY maxDiffLinesChanged)
        Q_PROPERTY(QString currentRevision READ currentRevision NOTIFY diffLoaded)
        Q_PROPERTY(QString currentScope READ currentScope NOTIFY diffLoaded)
        Q_PROPERTY(bool canPartialStage READ canPartialStage NOTIFY diffLoaded)
        Q_PROPERTY(int maxLineLength READ maxLineLength NOTIFY diffLoaded)
        Q_PROPERTY(QString viewMode READ viewMode WRITE setViewMode NOTIFY viewModeChanged)
        Q_PROPERTY(QVariantList splitOverviewMarkers READ splitOverviewMarkers NOTIFY diffLoaded)
        Q_PROPERTY(QVariantList inlineOverviewMarkers READ inlineOverviewMarkers NOTIFY diffLoaded)
        Q_PROPERTY(QVariantList hunkOverviewMarkers READ hunkOverviewMarkers NOTIFY diffLoaded)
        // A diff requested by loadDiff / loadCommitFileDiff is being read (the previous one stays
        // visible meanwhile).
        Q_PROPERTY(bool isLoading READ isLoading NOTIFY isLoadingChanged)
        Q_PROPERTY(QString loadingFilePath READ loadingFilePath NOTIFY loadingFilePathChanged)

        // Diff context control (`-U<n>`, -1 for full file). Changing it affects only the file on screen:
        // every other file opens with defaultContextLines (the user's setting).
        Q_PROPERTY(int contextLines READ contextLines WRITE setContextLines NOTIFY contextLinesChanged)
        Q_PROPERTY(bool isFullContext READ isFullContext NOTIFY contextLinesChanged)
        // Defaults from the settings (WorkspaceSessionViewModel pushes them).
        Q_PROPERTY(int defaultContextLines READ defaultContextLines NOTIFY diffDefaultsChanged)
        Q_PROPERTY(bool defaultWrapCode READ defaultWrapCode NOTIFY diffDefaultsChanged)
        Q_PROPERTY(bool defaultWrapMarkdown READ defaultWrapMarkdown NOTIFY diffDefaultsChanged)

        // Line history: diff restricted to a block (`git log -L`, no context lines), and block lines (new side)
        // to mark in a full diff (0 = none)
        Q_PROPERTY(bool isLineRangeDiff READ isLineRangeDiff NOTIFY diffLoaded)
        Q_PROPERTY(int highlightStartLine READ highlightStartLine NOTIFY highlightRangeChanged)
        Q_PROPERTY(int highlightEndLine READ highlightEndLine NOTIFY highlightRangeChanged)

        // Markdown preview & Rich Diff support
        Q_PROPERTY(bool isMarkdown READ isMarkdown NOTIFY diffLoaded)
        Q_PROPERTY(
            bool isMarkdownRendered READ isMarkdownRendered WRITE setMarkdownRendered NOTIFY markdownRenderedChanged)
        Q_PROPERTY(QVariantList markdownBlocks READ markdownBlocks NOTIFY markdownDocumentChanged)
        Q_PROPERTY(QVariantList markdownToc READ markdownToc NOTIFY markdownDocumentChanged)
        Q_PROPERTY(QString markdownSource READ markdownSource NOTIFY markdownDocumentChanged)
        Q_PROPERTY(QString markdownNotice READ markdownNotice NOTIFY markdownDocumentChanged)
        Q_PROPERTY(
            bool showMarkdownRichDiff READ showMarkdownRichDiff WRITE setShowMarkdownRichDiff NOTIFY showMarkdownRichDiffChanged)

        // Rich Binary / Image / Media / Archive / Font / Hex Preview support
        Q_PROPERTY(bool isSvgPreviewable READ isSvgPreviewable NOTIFY diffLoaded)
        Q_PROPERTY(bool isRichPreviewRendered READ isRichPreviewRendered WRITE setRichPreviewRendered NOTIFY richPreviewRenderedChanged)
        Q_PROPERTY(QString fileKind READ fileKind NOTIFY diffLoaded)
        Q_PROPERTY(QString formatBadge READ formatBadge NOTIFY diffLoaded)
        Q_PROPERTY(QString formatDescription READ formatDescription NOTIFY diffLoaded)
        Q_PROPERTY(QString oldImageUrl READ oldImageUrl NOTIFY diffLoaded)
        Q_PROPERTY(QString newImageUrl READ newImageUrl NOTIFY diffLoaded)
        Q_PROPERTY(QString diffImageUrl READ diffImageUrl NOTIFY diffLoaded)
        Q_PROPERTY(int oldImageWidth READ oldImageWidth NOTIFY diffLoaded)
        Q_PROPERTY(int oldImageHeight READ oldImageHeight NOTIFY diffLoaded)
        Q_PROPERTY(int newImageWidth READ newImageWidth NOTIFY diffLoaded)
        Q_PROPERTY(int newImageHeight READ newImageHeight NOTIFY diffLoaded)
        Q_PROPERTY(double imageDiffPercent READ imageDiffPercent NOTIFY diffLoaded)
        Q_PROPERTY(bool hasOldBlob READ hasOldBlob NOTIFY diffLoaded)
        Q_PROPERTY(bool hasNewBlob READ hasNewBlob NOTIFY diffLoaded)
        /// Passive document format the OS may open (see services/external_open_policy.hpp)
        Q_PROPERTY(bool canOpenExternally READ canOpenExternally NOTIFY diffLoaded)
        Q_PROPERTY(QString oldFileSizeText READ oldFileSizeText NOTIFY diffLoaded)
        Q_PROPERTY(QString newFileSizeText READ newFileSizeText NOTIFY diffLoaded)
        Q_PROPERTY(QString fileSizeDeltaText READ fileSizeDeltaText NOTIFY diffLoaded)
        Q_PROPERTY(QString oldFontFamily READ oldFontFamily NOTIFY diffLoaded)
        Q_PROPERTY(QString newFontFamily READ newFontFamily NOTIFY diffLoaded)
        Q_PROPERTY(QVariantList metadataRows READ metadataRows NOTIFY diffLoaded)
        Q_PROPERTY(QVariantList archiveEntries READ archiveEntries NOTIFY diffLoaded)
        Q_PROPERTY(int archiveAddedCount READ archiveAddedCount NOTIFY diffLoaded)
        Q_PROPERTY(int archiveRemovedCount READ archiveRemovedCount NOTIFY diffLoaded)
        Q_PROPERTY(int archiveModifiedCount READ archiveModifiedCount NOTIFY diffLoaded)
        Q_PROPERTY(int archiveUnchangedCount READ archiveUnchangedCount NOTIFY diffLoaded)
        Q_PROPERTY(QVariantList hexRows READ hexRows NOTIFY diffLoaded)
        Q_PROPERTY(bool hexTruncated READ hexTruncated NOTIFY diffLoaded)
        Q_PROPERTY(int hexChangedRows READ hexChangedRows NOTIFY diffLoaded)
        Q_PROPERTY(QString previewNotice READ previewNotice NOTIFY diffLoaded)
        Q_PROPERTY(bool canRevealInFileManager READ canRevealInFileManager NOTIFY diffLoaded)

    public:
        explicit DiffViewModel(gf::git::bl::GitDiffService& diffService, QObject* parent = nullptr);
        ~DiffViewModel() override;

        [[nodiscard]] DiffLineListModel* linesModel() noexcept { return &m_linesModel; }
        [[nodiscard]] SplitDiffListModel* splitModel() noexcept { return &m_splitModel; }
        [[nodiscard]] HunkDiffListModel* hunksModel() noexcept { return &m_hunkModel; }
        [[nodiscard]] BlameLineListModel* blameModel() noexcept { return &m_blameModel; }
        [[nodiscard]] QString filePath() const noexcept { return m_filePath; }
        [[nodiscard]] QString oldPath() const noexcept { return m_oldPath; }
        [[nodiscard]] QString languageName() const noexcept { return m_languageName; }
        [[nodiscard]] QString languageIcon() const noexcept { return m_languageIcon; }
        [[nodiscard]] int additionsCount() const noexcept { return m_additionsCount; }
        [[nodiscard]] int deletionsCount() const noexcept { return m_deletionsCount; }
        [[nodiscard]] bool isBinary() const noexcept { return m_isBinary; }
        [[nodiscard]] bool isNewFile() const noexcept { return m_isNewFile; }
        [[nodiscard]] bool isDeletedFile() const noexcept { return m_isDeletedFile; }
        [[nodiscard]] bool isRenamed() const noexcept { return m_isRenamed; }
        [[nodiscard]] bool isEmpty() const noexcept { return m_isEmpty; }
        [[nodiscard]] bool isTruncated() const noexcept { return m_isTruncated; }
        [[nodiscard]] int totalDiffLines() const noexcept { return m_totalDiffLines; }
        [[nodiscard]] int maxDiffLines() const noexcept { return m_maxDiffLines; }
        [[nodiscard]] QString currentRevision() const noexcept { return m_currentRevision; }
        [[nodiscard]] QString currentScope() const noexcept
        {
            return m_currentRevision.isEmpty() ? m_lastScope : QString{};
        }
        [[nodiscard]] bool canPartialStage() const noexcept;
        [[nodiscard]] int maxLineLength() const noexcept { return m_maxLineLength; }
        [[nodiscard]] QString viewMode() const noexcept { return m_viewMode; }
        [[nodiscard]] QVariantList splitOverviewMarkers() const noexcept { return m_splitOverviewMarkers; }
        [[nodiscard]] QVariantList inlineOverviewMarkers() const noexcept { return m_inlineOverviewMarkers; }
        [[nodiscard]] QVariantList hunkOverviewMarkers() const noexcept { return m_hunkOverviewMarkers; }
        [[nodiscard]] bool isLoading() const noexcept { return m_isLoading; }
        [[nodiscard]] QString loadingFilePath() const noexcept { return m_loadingFilePath; }

        [[nodiscard]] int contextLines() const noexcept { return m_contextLines; }
        [[nodiscard]] bool isFullContext() const noexcept { return m_contextLines < 0; }
        [[nodiscard]] int defaultContextLines() const noexcept { return m_defaultContextLines; }
        [[nodiscard]] bool defaultWrapCode() const noexcept { return m_defaultWrapCode; }
        [[nodiscard]] bool defaultWrapMarkdown() const noexcept { return m_defaultWrapMarkdown; }

        /// Settings defaults. Each applies at once to the current state (and the diff on screen):
        /// the user has just chosen it.
        void setDefaultContextLines(int lines);
        /// "inline" | "split" | "hunk"; other values are ignored.
        void setDefaultViewMode(const QString& mode);
        void setDefaultWrap(bool wrapCode, bool wrapMarkdown);
        void setDefaultMarkdownRendered(bool rendered);
        void setDefaultRichPreviewRendered(bool rendered);
        [[nodiscard]] bool isLineRangeDiff() const noexcept { return m_lastScope.startsWith(QLatin1String("lines:")); }
        [[nodiscard]] int highlightStartLine() const noexcept { return m_highlightStartLine; }
        [[nodiscard]] int highlightEndLine() const noexcept { return m_highlightEndLine; }
        [[nodiscard]] bool isMarkdown() const noexcept { return m_isMarkdown; }
        [[nodiscard]] bool isMarkdownRendered() const noexcept { return m_isMarkdown && m_preferMarkdownRendered; }
        [[nodiscard]] QVariantList markdownBlocks() const noexcept { return m_markdownBlocks; }
        [[nodiscard]] QVariantList markdownToc() const noexcept { return m_markdownToc; }
        [[nodiscard]] QString markdownSource() const noexcept { return m_markdownSource; }
        [[nodiscard]] QString markdownNotice() const noexcept { return m_markdownNotice; }
        [[nodiscard]] bool showMarkdownRichDiff() const noexcept { return m_showMarkdownRichDiff; }

        [[nodiscard]] bool isSvgPreviewable() const noexcept { return m_isSvgPreviewable; }
        [[nodiscard]] bool isRichPreviewRendered() const noexcept
        {
            if (m_isBinary) return true;
            return m_isSvgPreviewable && m_preferRichPreview;
        }
        [[nodiscard]] QString fileKind() const noexcept { return m_fileKind; }
        [[nodiscard]] QString formatBadge() const noexcept { return m_formatBadge; }
        [[nodiscard]] QString formatDescription() const noexcept { return m_formatDescription; }
        [[nodiscard]] bool isImage() const noexcept { return m_isImage; }
        [[nodiscard]] bool hasVisualPreview() const noexcept { return m_hasVisualPreview; }
        [[nodiscard]] QString oldImageUrl() const noexcept { return m_oldImageUrl; }
        [[nodiscard]] QString newImageUrl() const noexcept { return m_newImageUrl; }
        [[nodiscard]] QString diffImageUrl() const noexcept { return m_diffImageUrl; }
        [[nodiscard]] int oldImageWidth() const noexcept { return m_oldImageWidth; }
        [[nodiscard]] int oldImageHeight() const noexcept { return m_oldImageHeight; }
        [[nodiscard]] int newImageWidth() const noexcept { return m_newImageWidth; }
        [[nodiscard]] int newImageHeight() const noexcept { return m_newImageHeight; }
        [[nodiscard]] double imageDiffPercent() const noexcept { return m_imageDiffPercent; }
        [[nodiscard]] bool hasOldBlob() const noexcept { return m_hasOldBlob; }
        [[nodiscard]] bool hasNewBlob() const noexcept { return m_hasNewBlob; }
        [[nodiscard]] bool canOpenExternally() const;
        [[nodiscard]] QString oldFileSizeText() const noexcept { return m_oldFileSizeText; }
        [[nodiscard]] QString newFileSizeText() const noexcept { return m_newFileSizeText; }
        [[nodiscard]] QString fileSizeDeltaText() const noexcept { return m_fileSizeDeltaText; }
        [[nodiscard]] QString oldFontFamily() const noexcept { return m_oldFontFamily; }
        [[nodiscard]] QString newFontFamily() const noexcept { return m_newFontFamily; }
        [[nodiscard]] QVariantList metadataRows() const noexcept { return m_metadataRows; }
        [[nodiscard]] QVariantList archiveEntries() const noexcept { return m_archiveEntries; }
        [[nodiscard]] int archiveAddedCount() const noexcept { return m_archiveAddedCount; }
        [[nodiscard]] int archiveRemovedCount() const noexcept { return m_archiveRemovedCount; }
        [[nodiscard]] int archiveModifiedCount() const noexcept { return m_archiveModifiedCount; }
        [[nodiscard]] int archiveUnchangedCount() const noexcept { return m_archiveUnchangedCount; }
        [[nodiscard]] QVariantList hexRows() const noexcept { return m_hexRows; }
        [[nodiscard]] bool hexTruncated() const noexcept { return m_hexTruncated; }
        [[nodiscard]] int hexChangedRows() const noexcept { return m_hexChangedRows; }
        [[nodiscard]] QString previewNotice() const noexcept { return m_previewNotice; }
        [[nodiscard]] bool canRevealInFileManager() const noexcept { return m_canRevealInFileManager; }

        // Property setters also called as functions from QML (DiffToolbar, MarkdownToolbar,
        // MarkdownPreviewView): they must stay invokable.
        Q_INVOKABLE void setViewMode(const QString& mode);
        Q_INVOKABLE void setContextLines(int lines);
        Q_INVOKABLE void setMaxDiffLines(int maxLines);
        Q_INVOKABLE void expandContext(int delta = 15);
        Q_INVOKABLE void toggleFullContext();
        Q_INVOKABLE void setMarkdownRendered(bool rendered);
        Q_INVOKABLE void setShowMarkdownRichDiff(bool show);
        Q_INVOKABLE void setRichPreviewRendered(bool rendered);
        Q_INVOKABLE void openPreviewExternally(const QString& side = QStringLiteral("new"));
        Q_INVOKABLE void revealInFileManager() const;
        /// Line history: lines `startLine`-`endLine` (new side) to mark; 0, 0 clears. Kept until changed or clear().
        Q_INVOKABLE void setHighlightRange(int startLine, int endLine);
        /// First row of `viewMode` ("inline", "split", "hunk") showing a marked line, or -1.
        Q_INVOKABLE int firstHighlightedRow(const QString& viewMode) const;
        /// Lines of the file selected in the current diff, for a line history. In memory only (no git):
        /// {path, startLine, endLine, revision} where revision is a commit (sha, sha^, range base), "HEAD", or
        /// "INDEX" (line numbers of the staged version, converted later); {error, message} otherwise
        /// (error = "noHistory" for lines not committed yet, "unsupported" when lines cannot be resolved).
        Q_INVOKABLE QVariantMap selectionLineRange(const QString& target, int startRow, int endRow,
                                                   int hunkIndex = -1) const;
        /// Changed line numbers inside the hunk whose header sits at `headerRow` of `target`
        /// ("inline", "split", "hunk"). Returns {canApply, count, oldLineNumbers, newLineNumbers}.
        Q_INVOKABLE QVariantMap hunkPatchSelectionForRow(const QString& target, int headerRow) const;
        /// Changed line numbers inside rows `[startRow, endRow]` of `target` ("inline", "split-left",
        /// "split-right", "hunk"). Returns {canApply, count, oldLineNumbers, newLineNumbers}.
        Q_INVOKABLE QVariantMap linesPatchSelection(const QString& target, int startRow, int endRow,
                                                    int hunkIndex = -1) const;
        Q_INVOKABLE QString extractSelectedText(const QString& target,
                                                int startRow, int startCol,
                                                int endRow, int endCol,
                                                int hunkIndex = -1) const;

        // Asynchronous, "latest wins": git runs on a background thread, only the result of the
        // most recent request is applied (diffLoaded / blameLoaded).
        // They return whether a request was started.
        Q_INVOKABLE bool loadDiff(const QString& repoPath, const QString& filePath, const QString& scope);
        Q_INVOKABLE bool loadCommitFileDiff(const QString& repoPath, const QString& commitSha, const QString& filePath);
        /// The commit's diff restricted to the block `startLine`-`endLine` of `filePath` in that commit.
        Q_INVOKABLE bool loadCommitLineRangeDiff(const QString& repoPath, const QString& commitSha,
                                                 const QString& filePath, int startLine, int endLine);
        Q_INVOKABLE bool loadCommitRangeFileDiff(const QString& repoPath,
                                                 const QString& baseRevision,
                                                 const QString& headSha,
                                                 const QString& filePath);
        bool loadBlame(const QString& repoPath, const QString& revision, const QString& filePath);
        Q_INVOKABLE void clear();

        /// Test helper: processes events until the requested diff and blame have been applied.
        bool waitForIdle(int timeoutMs = 10000);

    signals:
        void diffLoaded();
        void blameLoaded();
        void viewModeChanged();
        void contextLinesChanged();
        void diffDefaultsChanged();
        void maxDiffLinesChanged();
        void markdownRenderedChanged();
        void highlightRangeChanged();
        void markdownDocumentChanged();
        void showMarkdownRichDiffChanged();
        void richPreviewRenderedChanged();
        void isLoadingChanged();
        void loadingFilePathChanged();

    private:
        struct DiffFingerprint
        {
            std::uint64_t hash = 0;
            std::size_t hunkCount = 0;
            std::size_t totalLineCount = 0;
            int additionsCount = 0;
            int deletionsCount = 0;
            int maxDiffLines = 0;
            bool isBinary = false;
            bool isNewFile = false;
            bool isDeletedFile = false;
            bool isRenamed = false;

            bool operator==(const DiffFingerprint&) const = default;
        };

        struct PreparedDiff;
        struct DiffFetch;
        struct BlameFetch;

#ifndef Q_MOC_RUN
        static DiffFingerprint computeDiffFingerprint(const gf::git::bo::FileDiff& diff, int maxDiffLines) noexcept;
        static void prepareFetch(DiffFetch& fetch, const std::function<bool()>& isCurrent = {});
        static void prepareFileDiff(const gf::git::bo::FileDiff& diff,
                                    int maxDiffLines,
                                    const std::vector<gf::core::syntax::MarkdownLineState>* newFileSeedStates,
                                    PreparedDiff& out,
                                    const std::function<bool()>& isCurrent = {});
        static void prepareMarkdown(const std::expected<std::string, gf::git::ports::GitOpsError>& contentRes,
                                    const std::string& deletedFallbackNotice,
                                    const gf::git::bo::FileDiff& diff,
                                    PreparedDiff& out,
                                    std::vector<gf::core::syntax::MarkdownLineState>& outSeedStates);
        static void buildMarkdownDocument(const std::string& content, const gf::git::bo::FileDiff& diff,
                                          PreparedDiff& out);
#endif

        // GUI thread.
        bool reloadCurrentDiff();
        void applyFetchedDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                              const QString& scope, int contextLines, int maxDiffLines, DiffFetch& fetch);
        void applyPreparedDiff(PreparedDiff& prepared);
        [[nodiscard]] bool isShowingDiff(const QString& repoPath, const QString& filePath, const QString& revision,
                                         const QString& scope, int contextLines, int maxDiffLines) const;
        /// A different file (or revision) gets the default context; a reload of the same one keeps its own.
        void resetContextForTarget(const QString& targetKey);
        /// Hunk view: first row of hunk `hunkIndex`'s code lines and how many there are (-1, 0 if none).
        [[nodiscard]] std::pair<int, int> hunkCodeRows(int hunkIndex) const;
        /// Index in DiffLineListModel::flatLines() of a row of `target` ("inline", "split-left", "split-right",
        /// "hunk"; hunk rows are relative to hunk `hunkIndex` when >= 0), or -1.
        [[nodiscard]] int flatIndexForRow(const QString& target, int row, int hunkIndex) const;
        void setLoading(bool loading);
        void setLoadingFilePath(const QString& filePath);
        void cancelPendingBlame();
        void releaseTemporaryFonts();
        void clearRichPreviewState();
        void applyPreparedRichPreview(PreparedDiff& prepared);

        gf::git::bl::GitDiffService& m_diffService;
        std::uint64_t m_instanceId = 0;
        DiffLineListModel m_linesModel;
        SplitDiffListModel m_splitModel;
        HunkDiffListModel m_hunkModel;
        BlameLineListModel m_blameModel;

        QString m_filePath;
        QString m_oldPath;
        QString m_languageName;
        QString m_languageIcon;
        QString m_currentRepoPath;
        QString m_currentRevision;
        QString m_lastScope;
        int m_highlightStartLine = 0;
        int m_highlightEndLine = 0;
        QString m_viewMode = QStringLiteral("split");
        int m_contextLines = 10;
        int m_lastNonFullContextLines = 10;
        int m_lastContextLines = 10;
        int m_defaultContextLines = 10;
        bool m_defaultWrapCode = false;
        bool m_defaultWrapMarkdown = true;
        QString m_contextTargetKey; // file the current context belongs to (set when its load starts)
        int m_maxDiffLines = 5000;
        int m_lastMaxDiffLines = 5000;
        int m_additionsCount = 0;
        int m_deletionsCount = 0;
        int m_totalDiffLines = 0;
        bool m_isTruncated = false;
        bool m_isBinary = false;
        bool m_isNewFile = false;
        bool m_isDeletedFile = false;
        bool m_isRenamed = false;
        bool m_isEmpty = true;
        bool m_isMarkdown = false;
        bool m_preferMarkdownRendered = false;
        bool m_showMarkdownRichDiff = true;
        int m_maxLineLength = 0;
        bool m_isBlameLoading = false;
        std::optional<DiffFingerprint> m_lastFingerprint;

        QVariantList m_splitOverviewMarkers;
        QVariantList m_inlineOverviewMarkers;
        QVariantList m_hunkOverviewMarkers;
        QVariantList m_markdownBlocks;
        QVariantList m_markdownToc;
        QString m_markdownSource;
        QString m_markdownNotice;

        // Rich preview state
        bool m_isSvgPreviewable = false;
        bool m_preferRichPreview = false;
        QString m_fileKind;
        QString m_formatBadge;
        QString m_formatDescription;
        bool m_isImage = false;
        bool m_hasVisualPreview = false;
        QString m_oldImageUrl;
        QString m_newImageUrl;
        QString m_diffImageUrl;
        int m_oldImageWidth = 0;
        int m_oldImageHeight = 0;
        int m_newImageWidth = 0;
        int m_newImageHeight = 0;
        double m_imageDiffPercent = 0.0;
        bool m_hasOldBlob = false;
        bool m_hasNewBlob = false;
        qint64 m_oldFileSize = 0;
        qint64 m_newFileSize = 0;
        QString m_oldFileSizeText;
        QString m_newFileSizeText;
        QString m_fileSizeDeltaText;
        QString m_oldFontFamily;
        QString m_newFontFamily;
        int m_oldFontId = -1;
        int m_newFontId = -1;
        QVariantList m_metadataRows;
        QVariantList m_archiveEntries;
        int m_archiveAddedCount = 0;
        int m_archiveRemovedCount = 0;
        int m_archiveModifiedCount = 0;
        int m_archiveUnchangedCount = 0;
        QVariantList m_hexRows;
        bool m_hexTruncated = false;
        int m_hexChangedRows = 0;
        QString m_previewNotice;
        bool m_canRevealInFileManager = false;

        bool m_isLoading = false;
        QString m_loadingFilePath;
        LatestRequest m_diffRequest;
        LatestRequest m_blameRequest;
        // Private read lane: selection reads never wait behind the session's mutations.
        // Declared last: destroyed first, waiting for its tasks while this object is alive.
        std::unique_ptr<SerialGitExecutor> m_readExecutor;
    };
} // namespace gf::desktop
