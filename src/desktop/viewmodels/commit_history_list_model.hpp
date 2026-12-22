#pragma once

#include "desktop/viewmodels/commit_graph_layout_engine.hpp"
#include "desktop/services/remote_avatar_source.hpp"

#include <QAbstractListModel>
#include <QNetworkAccessManager>
#include <QSet>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#ifndef Q_MOC_RUN
#include "core/modules/git/bo/history_models.hpp"
#else
namespace gf::git::bo
{
    struct GitCommitLogItem;
}
#endif

namespace gf::desktop
{
    /// Line history (history of a selection): what one listed commit did to the tracked block.
    struct LineHistoryInfo
    {
        QString path;           // the file's path in this commit
        int startLine = 0;      // block lines in this commit's version (0 = unknown, e.g. a clean merge)
        int endLine = 0;
        int additions = 0;
        int deletions = 0;
        bool touchesBlock = false; // false: a commit of the file that left the block alone ("all file commits")
        bool blockDeleted = false; // the commit removed every line of the block
    };

    class CommitHistoryListModel final : public QAbstractListModel
    {
        Q_OBJECT

        Q_PROPERTY(int maxLanes READ maxLanes NOTIFY maxLanesChanged)
        Q_PROPERTY(int preferredBranchColWidth READ preferredBranchColWidth NOTIFY preferredColumnWidthsChanged)
        Q_PROPERTY(int preferredMessageColWidth READ preferredMessageColWidth NOTIFY preferredColumnWidthsChanged)
        Q_PROPERTY(QString searchFilter READ searchFilter WRITE setSearchFilter NOTIFY searchFilterChanged)
        Q_PROPERTY(int totalCommitsCount READ totalCommitsCount NOTIFY totalCommitsCountChanged)
        // Every model reset changes the row count (new commits, WIP row, filter): not only the search
        Q_PROPERTY(int filteredCommitsCount READ rowCount NOTIFY filteredCommitsCountChanged)

    public:
        enum Roles
        {
            ShaRole = Qt::UserRole + 1,
            ShortShaRole,
            SubjectRole,
            BodyRole,
            AuthorNameRole,
            AuthorEmailRole,
            AuthorDateRole,
            DecorationsRole,
            ParentsRole,
            AuthorAvatarUrlRole,
            AuthorInitialsRole,
            AuthorColorRole,
            StructuredDecorationsRole,
            AuthorDateFormattedRole,
            CommitterNameRole,
            CommitterEmailRole,
            CommitterDateFormattedRole,
            CommitterAvatarUrlRole,
            CommitterInitialsRole,
            GraphLaneRole,
            GraphColorRole,
            GraphRoutesRole,
            IsMergeRole,
            IsOrphanRole,
            IsStashRole,
            StashSelectorRole,
            BranchCommitCountRole,
            InferredBranchRole,
            InferredBranchColorRole,
            InferredBranchBgColorRole,
            LineRangeStartRole,
            LineRangeEndRole,
            LineAdditionsRole,
            LineDeletionsRole,
            TouchesSelectionRole,
            HistoryPathRole,
            LineBlockDeletedRole
        };

        explicit CommitHistoryListModel(QObject* parent = nullptr);
        ~CommitHistoryListModel() override = default;

        [[nodiscard]] int rowCount(const QModelIndex& parent = QModelIndex()) const override;
        [[nodiscard]] QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
        [[nodiscard]] QHash<int, QByteArray> roleNames() const override;

        void setCommits(std::vector<git::bo::GitCommitLogItem> commits, bool isFullDag = true);
        /// Filtered history (file history): the branch of each commit, inferred on the full graph by the
        /// caller (the filtered list has no parent chains to infer it from). Kept until the next setCommits.
        void setInferredBranches(std::unordered_map<std::string, InferredBranchInfo> inferred);
        /// Line history: per-commit block info, kept until the next setCommits. Commits without an entry
        /// report no block (TouchesSelectionRole false).
        void setLineHistoryInfo(std::unordered_map<std::string, LineHistoryInfo> info);
        /// SHAs of the listed commits (WIP excluded), in list order.
        [[nodiscard]] std::vector<std::string> commitShas() const;
        [[nodiscard]] QStringList knownRemotes() const { return m_knownRemotes; }
        void setKnownRemotes(QStringList remotes);
        void setWip(bool hasWip, int changedFilesCount = 0);

        [[nodiscard]] int maxLanes() const noexcept { return m_maxLanes; }
        [[nodiscard]] int preferredBranchColWidth() const noexcept { return m_preferredBranchColWidth; }
        [[nodiscard]] int preferredMessageColWidth() const noexcept { return m_preferredMessageColWidth; }
        [[nodiscard]] QString searchFilter() const noexcept { return m_searchFilter; }
        void setSearchFilter(const QString& filter);
        [[nodiscard]] int totalCommitsCount() const noexcept { return static_cast<int>(m_rawCommits.size()); }
        Q_INVOKABLE [[nodiscard]] QVariantMap getCommit(int index) const;
        /// The first of targetBranchesAt(): the branch a drop on the row goes to when there is no choice.
        Q_INVOKABLE [[nodiscard]] QString findTargetBranchAt(int index, const QString& excludeBranch) const;
        /// Every branch a branch dropped on row `index` can target: local branches first, then remote ones, in
        /// the order of the row's badges, without `excludeBranch` (nor its local/remote counterpart), tags or stashes.
        Q_INVOKABLE [[nodiscard]] QStringList targetBranchesAt(int index, const QString& excludeBranch) const;
        /// "<remote>/<branch>" for one of the repository's remotes ("feature/x" is a local branch).
        Q_INVOKABLE [[nodiscard]] bool isRemoteBranchName(const QString& name) const;
        // Total reachable commits up to `sha` on the full DAG (matches `git rev-list --count <sha>`), or 0 when unavailable.
        Q_INVOKABLE [[nodiscard]] int reachableCommitCount(const QString& sha) const;
        // Line history: the nearest row after (`step` 1) or before (-1) `fromRow` whose commit touched the block, or -1.
        Q_INVOKABLE [[nodiscard]] int nextRowTouchingSelection(int fromRow, int step) const;
        // Row of the commit with this SHA in the (filtered) list, or -1.
        Q_INVOKABLE [[nodiscard]] int indexOfSha(const QString& sha) const;
        // SHA of the commit HEAD points to (attached or detached), empty when it isn't in the list.
        [[nodiscard]] QString headSha() const noexcept { return m_headSha; }

        struct MultiSelectRangeAnalysis
        {
            QStringList shas;
            bool isContiguousRange = false;
            bool blockedByBranchScope = false;
            QString baseRevision;
            QString headSha;
            QString referenceBranch;
        };

        /// Returns true if `index` refers to a real Git commit (not WIP and not a stash entry).
        [[nodiscard]] Q_INVOKABLE bool isSelectableCommitRow(int index) const noexcept;
        /// Returns true if `shaA` and `shaB` lie on the same `--first-parent` chain in the DAG.
        [[nodiscard]] bool isOnFirstParentLine(const QString& shaA, const QString& shaB) const;
        /// Resolves a Shift+Click range between `anchorIndex` and `targetIndex`.
        /// When `branchOnly` is true, follows only the `--first-parent` chain between the two commits.
        [[nodiscard]] MultiSelectRangeAnalysis resolveRangeSelection(int anchorIndex, int targetIndex, bool branchOnly) const;
        /// Filters `shas` keeping only commits on the `--first-parent` line of `anchorSha`, ordered as in the view.
        [[nodiscard]] QStringList filterCommitsByFirstParentLine(const QStringList& shas, const QString& anchorSha) const;
        /// Orders `shas` according to the current history list and checks whether they form a contiguous `--first-parent` chain.
        [[nodiscard]] MultiSelectRangeAnalysis analyzeSelection(const QStringList& shas, const QString& anchorSha) const;
        /// Returns the inferred branch label for a commit SHA, or empty if unknown.
        [[nodiscard]] QString inferredBranchForSha(const QString& sha) const;

        [[nodiscard]] static QString cachedAvatarForEmail(const QString& rawEmail);
        static void cacheAvatarForEmail(const QString& rawEmail, const QString& avatarUrl);

        signals :

        void maxLanesChanged();
        void preferredColumnWidthsChanged();
        void searchFilterChanged(const QString& filter);
        void filteredCommitsCountChanged();
        void totalCommitsCountChanged();

    private:
        using GraphItem = CommitGraphNode;

        void indexAvatarsFromCommits();
        void resolveMissingAvatars();
        void resolveMissingAvatarsFromGitHub();
        void resolveMissingAvatarsFromRemote();
        void notifyAvatarsChanged();
        // Model resets that defer property notifications to after endResetModel(): QML must not read the
        // properties (or the rows) of a model that is half-way through a reset
        void beginReset();
        void endReset();
        void notifyMaxLanes();
        void notifyColumnWidths();
        int m_resetDepth = 0;
        bool m_pendingMaxLanes = false;
        bool m_pendingColumnWidths = false;
        bool m_onlineAvatarLookup = false;

    public:
        /// Allows the GitHub avatar lookup (sends author e-mail addresses to api.github.com). Off by default.
        void setOnlineAvatarLookup(bool enabled);
        /// Server of the repository's remote the avatars are looked up on. An empty source (no remote)
        /// keeps the GitHub heuristics; a remote with an unsupported server shows initials only.
        void setAvatarSource(services::RemoteAvatarSource source);

    private:
        void applyWipAndRebuild();
        void rebuildGraph();
        void recomputePreferredColumnWidths();
        void computeBranchCommitCounts();
        void computeInferredBranches();
        [[nodiscard]] int branchCommitCountForCommit(const git::bo::GitCommitLogItem& commit) const noexcept;
        [[nodiscard]] const InferredBranchInfo* inferredBranchForCommit(const git::bo::GitCommitLogItem& commit) const noexcept;
        [[nodiscard]] const LineHistoryInfo* lineInfoForCommit(const git::bo::GitCommitLogItem& commit) const noexcept;

        QString m_searchFilter;
        QStringList m_knownRemotes;
        std::vector<git::bo::GitCommitLogItem> m_rawCommits;
        std::vector<git::bo::GitCommitLogItem> m_commits;
        std::vector<GraphItem> m_graphItems;
        std::unordered_map<std::string, int> m_branchCommitCounts;
        std::unordered_map<std::string, InferredBranchInfo> m_inferredBranches;
        bool m_inferredBranchesExternal = false; // set by setInferredBranches: not recomputed locally
        std::unordered_map<std::string, LineHistoryInfo> m_lineHistoryInfo;
        std::unordered_map<std::string, int> m_rawShaToIdx;
        std::vector<std::vector<int>> m_rawParentsIdx;
        mutable std::unordered_map<std::string, int> m_reachableCountCache;
        mutable std::vector<std::uint32_t> m_reachableVisitStamp;
        mutable std::uint32_t m_reachableCurrentStamp = 0;
        QNetworkAccessManager m_networkManager;
        QSet<QString> m_queriedEmails; // "host|e-mail|role" already looked up in this session
        services::RemoteAvatarSource m_avatarSource;
        enum class AvatarTokenState { NotRequested, Pending, Ready };
        AvatarTokenState m_avatarTokenState = AvatarTokenState::NotRequested;
        std::uint64_t m_avatarSourceGeneration = 0;
        int m_avatarLookupsInFlight = 0;
        bool m_avatarLookupBlocked = false; // rate limited or unauthorized: stop until the source changes
        QString m_headSha;
        bool m_isFullDag = true;
        bool m_hasWip = false;
        int m_wipCount = 0;
        int m_maxLanes = 1;
        int m_preferredBranchColWidth = 220;
        int m_preferredMessageColWidth = 280;
    };
} // namespace gf::desktop
