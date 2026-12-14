#include "desktop/viewmodels/commit_history_list_model.hpp"
#include "desktop/services/author_avatar_helper.hpp"

#include <QDateTime>
#include <QFont>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QRegularExpression>
#include <QVariantMap>
#include <utility>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        QString computeCommitAvatarUrl(const git::bo::GitCommitLogItem& c)
        {
            return AuthorAvatarHelper::computeCommitAvatarUrl(
                QString::fromStdString(c.authorName),
                QString::fromStdString(c.authorEmail),
                QString::fromStdString(c.committerName),
                QString::fromStdString(c.committerEmail));
        }

        QString formatCommitDate(const QString& isoStr)
        {
            QDateTime dt = QDateTime::fromString(isoStr, Qt::ISODate);
            if (!dt.isValid())
            {
                return isoStr;
            }
            return dt.toString(QStringLiteral("dd/MM/yyyy @ HH:mm"));
        }

        // `git log %D` marks the checked-out commit as "HEAD -> <branch>", or plain "HEAD" when detached.
        QString findHeadSha(const std::vector<gf::git::bo::GitCommitLogItem>& commits)
        {
            for (const auto& c : commits)
            {
                for (const auto& decStd : c.refDecorations)
                {
                    const QString dec = QString::fromStdString(decStd).trimmed();
                    if (dec == QLatin1String("HEAD") || dec.startsWith(QLatin1String("HEAD -> ")))
                    {
                        return QString::fromStdString(c.sha);
                    }
                }
            }
            return {};
        }

        QString extractStashSelector(const std::vector<std::string>& decs)
        {
            return CommitGraphLayoutEngine::extractStashSelector(decs);
        }

        bool isStashCommit(const git::bo::GitCommitLogItem& c)
        {
            return CommitGraphLayoutEngine::isStashCommit(c);
        }

        QVariantList computeStructuredDecorations(const std::vector<std::string>& rawDecorations,
                                                  const QStringList& knownRemotes)
        {
            return CommitGraphLayoutEngine::computeStructuredDecorations(rawDecorations, knownRemotes);
        }

        bool isSameBranchRef(const QString& a, const QString& b)
        {
            if (a.isEmpty() || b.isEmpty()) return false;
            if (a == b) return true;
            const QString cleanA = a.startsWith(QLatin1String("origin/")) ? a.mid(7) : a;
            const QString cleanB = b.startsWith(QLatin1String("origin/")) ? b.mid(7) : b;
            return cleanA == cleanB;
        }

        /// Extracts `Co-authored-by: Name <email>` trailers from a commit body, skipping the
        /// main author and duplicates (matched by e-mail, case-insensitive).
        QVariantList computeCoAuthors(const git::bo::GitCommitLogItem& c, const bool allowOnlineAvatars)
        {
            static const QRegularExpression kCoAuthorRe(
                QStringLiteral("^\\s*co-authored-by\\s*:\\s*(.*?)\\s*<([^>]*)>\\s*$"),
                QRegularExpression::CaseInsensitiveOption | QRegularExpression::MultilineOption);

            QVariantList result;
            QSet<QString> seenEmails;
            seenEmails.insert(QString::fromStdString(c.authorEmail).trimmed().toLower());

            auto it = kCoAuthorRe.globalMatch(QString::fromStdString(c.body));
            while (it.hasNext())
            {
                const auto match = it.next();
                const QString name = match.captured(1).trimmed();
                const QString email = match.captured(2).trimmed();
                const QString key = email.toLower();
                if ((name.isEmpty() && email.isEmpty()) || (!key.isEmpty() && seenEmails.contains(key)))
                {
                    continue;
                }
                seenEmails.insert(key);

                const QString displayName = name.isEmpty() ? email : name;
                QVariantMap entry;
                entry[QStringLiteral("name")] = displayName;
                entry[QStringLiteral("email")] = email;
                entry[QStringLiteral("avatarUrl")] = allowOnlineAvatars
                    ? AuthorAvatarHelper::computeAvatarUrl(displayName, email)
                    : QString();
                entry[QStringLiteral("initials")] = AuthorAvatarHelper::computeInitials(displayName);
                entry[QStringLiteral("color")] = AuthorAvatarHelper::computeAuthorColor(displayName, email);
                result.append(entry);
            }
            return result;
        }
    } // namespace

    CommitHistoryListModel::CommitHistoryListModel(QObject* parent)
        : QAbstractListModel(parent)
    {
    }

    int CommitHistoryListModel::rowCount(const QModelIndex& parent) const
    {
        if (parent.isValid())
        {
            return 0;
        }
        return static_cast<int>(m_commits.size());
    }

    QVariant CommitHistoryListModel::data(const QModelIndex& index, int role) const
    {
        if (!index.isValid() || index.row() < 0 ||
            index.row() >= static_cast<int>(m_commits.size()))
        {
            return {};
        }

        std::size_t idx = static_cast<std::size_t>(index.row());
        const auto& c = m_commits[idx];

        switch (role)
        {
        case Qt::DisplayRole:
        case SubjectRole:
            return QString::fromStdString(c.subject);
        case ShaRole:
            return QString::fromStdString(c.sha);
        case ShortShaRole:
            return QString::fromStdString(c.shortSha);
        case BodyRole:
            return QString::fromStdString(c.body);
        case AuthorNameRole:
            return QString::fromStdString(c.authorName);
        case AuthorEmailRole:
            return QString::fromStdString(c.authorEmail);
        case AuthorDateRole:
            return QString::fromStdString(c.authorDateIso);
        case AuthorDateFormattedRole:
            return formatCommitDate(QString::fromStdString(c.authorDateIso));
        case DecorationsRole:
            {
                QStringList list;
                for (const auto& dec : c.refDecorations)
                {
                    list.append(QString::fromStdString(dec));
                }
                return list;
            }
        case ParentsRole:
            {
                QStringList list;
                for (const auto& p : c.parents)
                {
                    list.append(QString::fromStdString(p));
                }
                return list;
            }
        case AuthorAvatarUrlRole:
            return m_onlineAvatarLookup ? computeCommitAvatarUrl(c) : QString();
        case AuthorInitialsRole:
            return AuthorAvatarHelper::computeInitials(QString::fromStdString(c.authorName));
        case AuthorColorRole:
            return AuthorAvatarHelper::computeAuthorColor(QString::fromStdString(c.authorName),
                                                            QString::fromStdString(c.authorEmail));
        case StructuredDecorationsRole:
            return computeStructuredDecorations(c.refDecorations, m_knownRemotes);
        case CommitterNameRole:
            return QString::fromStdString(c.committerName);
        case CommitterEmailRole:
            return QString::fromStdString(c.committerEmail);
        case CommitterDateFormattedRole:
            return formatCommitDate(QString::fromStdString(c.committerDateIso));
        case CommitterAvatarUrlRole:
            return m_onlineAvatarLookup
                ? AuthorAvatarHelper::computeAvatarUrl(QString::fromStdString(c.committerName),
                                                       QString::fromStdString(c.committerEmail))
                : QString();
        case CommitterInitialsRole:
            return AuthorAvatarHelper::computeInitials(QString::fromStdString(c.committerName));
        case GraphLaneRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].lane : 0;
        case GraphColorRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].color : QStringLiteral("#06B6D4");
        case GraphRoutesRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].routes : QVariantList{};
        case IsMergeRole:
            return !isStashCommit(c) && c.parents.size() > 1;
        case IsOrphanRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].isOrphan : false;
        case IsStashRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].isStash : isStashCommit(c);
        case StashSelectorRole:
            return (idx < m_graphItems.size()) ? m_graphItems[idx].stashSelector : extractStashSelector(c.refDecorations);
        case BranchCommitCountRole:
            return branchCommitCountForCommit(c);
        case InferredBranchRole:
            if (const auto* info = inferredBranchForCommit(c)) return info->name;
            return QString{};
        case InferredBranchColorRole:
            if (const auto* info = inferredBranchForCommit(c)) return info->borderColor;
            return QString{};
        case InferredBranchBgColorRole:
            if (const auto* info = inferredBranchForCommit(c)) return info->bgColor;
            return QString{};
        case LineRangeStartRole:
            if (const auto* line = lineInfoForCommit(c)) return line->startLine;
            return 0;
        case LineRangeEndRole:
            if (const auto* line = lineInfoForCommit(c)) return line->endLine;
            return 0;
        case LineAdditionsRole:
            if (const auto* line = lineInfoForCommit(c)) return line->additions;
            return 0;
        case LineDeletionsRole:
            if (const auto* line = lineInfoForCommit(c)) return line->deletions;
            return 0;
        case TouchesSelectionRole:
            if (const auto* line = lineInfoForCommit(c)) return line->touchesBlock;
            return false;
        case HistoryPathRole:
            if (const auto* line = lineInfoForCommit(c)) return line->path;
            return QString{};
        case LineBlockDeletedRole:
            if (const auto* line = lineInfoForCommit(c)) return line->blockDeleted;
            return false;
        default:
            return {};
        }
    }

    QHash<int, QByteArray> CommitHistoryListModel::roleNames() const
    {
        return {
            {ShaRole, "sha"},
            {ShortShaRole, "shortSha"},
            {SubjectRole, "subject"},
            {BodyRole, "body"},
            {AuthorNameRole, "authorName"},
            {AuthorEmailRole, "authorEmail"},
            {AuthorDateRole, "authorDate"},
            {DecorationsRole, "decorations"},
            {ParentsRole, "parents"},
            {AuthorAvatarUrlRole, "authorAvatarUrl"},
            {AuthorInitialsRole, "authorInitials"},
            {AuthorColorRole, "authorColor"},
            {StructuredDecorationsRole, "structuredDecorations"},
            {AuthorDateFormattedRole, "authorDateFormatted"},
            {CommitterNameRole, "committerName"},
            {CommitterEmailRole, "committerEmail"},
            {CommitterDateFormattedRole, "committerDateFormatted"},
            {CommitterAvatarUrlRole, "committerAvatarUrl"},
            {CommitterInitialsRole, "committerInitials"},
            {GraphLaneRole, "graphLane"},
            {GraphColorRole, "graphColor"},
            {GraphRoutesRole, "graphRoutes"},
            {IsMergeRole, "isMerge"},
            {IsOrphanRole, "isOrphan"},
            {IsStashRole, "isStash"},
            {StashSelectorRole, "stashSelector"},
            {BranchCommitCountRole, "branchCommitCount"},
            {InferredBranchRole, "inferredBranch"},
            {InferredBranchColorRole, "inferredBranchColor"},
            {InferredBranchBgColorRole, "inferredBranchBgColor"},
            {LineRangeStartRole, "lineRangeStart"},
            {LineRangeEndRole, "lineRangeEnd"},
            {LineAdditionsRole, "lineAdditions"},
            {LineDeletionsRole, "lineDeletions"},
            {TouchesSelectionRole, "touchesSelection"},
            {HistoryPathRole, "historyPath"},
            {LineBlockDeletedRole, "lineBlockDeleted"}
        };
    }

    QVariantMap CommitHistoryListModel::getCommit(int index) const
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_commits.size())
        {
            return {};
        }
        std::size_t idx = static_cast<std::size_t>(index);
        const auto& c = m_commits[idx];

        QVariantMap map;
        map[QStringLiteral("sha")] = QString::fromStdString(c.sha);
        map[QStringLiteral("shortSha")] = QString::fromStdString(c.shortSha);
        map[QStringLiteral("subject")] = QString::fromStdString(c.subject);
        map[QStringLiteral("body")] = QString::fromStdString(c.body);
        map[QStringLiteral("authorName")] = QString::fromStdString(c.authorName);
        map[QStringLiteral("authorEmail")] = QString::fromStdString(c.authorEmail);
        map[QStringLiteral("authorDate")] = QString::fromStdString(c.authorDateIso);
        map[QStringLiteral("authorDateFormatted")] = formatCommitDate(QString::fromStdString(c.authorDateIso));
        map[QStringLiteral("authorAvatarUrl")] = m_onlineAvatarLookup ? computeCommitAvatarUrl(c) : QString();
        map[QStringLiteral("authorInitials")] = AuthorAvatarHelper::computeInitials(QString::fromStdString(c.authorName));
        map[QStringLiteral("authorColor")] = AuthorAvatarHelper::computeAuthorColor(
            QString::fromStdString(c.authorName), QString::fromStdString(c.authorEmail));

        map[QStringLiteral("coAuthors")] = computeCoAuthors(c, m_onlineAvatarLookup);

        map[QStringLiteral("committerName")] = QString::fromStdString(c.committerName);
        map[QStringLiteral("committerEmail")] = QString::fromStdString(c.committerEmail);
        map[QStringLiteral("committerDateFormatted")] = formatCommitDate(QString::fromStdString(c.committerDateIso));
        map[QStringLiteral("committerAvatarUrl")] = m_onlineAvatarLookup
            ? AuthorAvatarHelper::computeAvatarUrl(
                QString::fromStdString(c.committerName), QString::fromStdString(c.committerEmail))
            : QString();
        map[QStringLiteral("committerInitials")] = AuthorAvatarHelper::computeInitials(
            QString::fromStdString(c.committerName));

        QStringList decList;
        for (const auto& d : c.refDecorations) decList << QString::fromStdString(d);
        map[QStringLiteral("decorations")] = decList;

        QStringList pList;
        for (const auto& p : c.parents) pList << QString::fromStdString(p);
        map[QStringLiteral("parents")] = pList;

        map[QStringLiteral("structuredDecorations")] = computeStructuredDecorations(c.refDecorations, m_knownRemotes);

        const bool isStash = isStashCommit(c);
        if (idx < m_graphItems.size())
        {
            map[QStringLiteral("graphLane")] = m_graphItems[idx].lane;
            map[QStringLiteral("graphColor")] = m_graphItems[idx].color;
            map[QStringLiteral("graphRoutes")] = m_graphItems[idx].routes;
            map[QStringLiteral("isOrphan")] = m_graphItems[idx].isOrphan;
            map[QStringLiteral("isStash")] = m_graphItems[idx].isStash;
            map[QStringLiteral("stashSelector")] = m_graphItems[idx].stashSelector;
        }
        else
        {
            map[QStringLiteral("isStash")] = isStash;
            map[QStringLiteral("stashSelector")] = extractStashSelector(c.refDecorations);
        }
        map[QStringLiteral("isMerge")] = (!isStash && c.parents.size() > 1);
        map[QStringLiteral("branchCommitCount")] = branchCommitCountForCommit(c);
        if (const auto* info = inferredBranchForCommit(c))
        {
            map[QStringLiteral("inferredBranch")] = info->name;
            map[QStringLiteral("inferredBranchColor")] = info->borderColor;
            map[QStringLiteral("inferredBranchBgColor")] = info->bgColor;
        }
        else
        {
            map[QStringLiteral("inferredBranch")] = QString{};
            map[QStringLiteral("inferredBranchColor")] = QString{};
            map[QStringLiteral("inferredBranchBgColor")] = QString{};
        }
        const auto* line = lineInfoForCommit(c);
        map[QStringLiteral("lineRangeStart")] = line ? line->startLine : 0;
        map[QStringLiteral("lineRangeEnd")] = line ? line->endLine : 0;
        map[QStringLiteral("lineAdditions")] = line ? line->additions : 0;
        map[QStringLiteral("lineDeletions")] = line ? line->deletions : 0;
        map[QStringLiteral("touchesSelection")] = line ? line->touchesBlock : false;
        map[QStringLiteral("historyPath")] = line ? line->path : QString{};
        map[QStringLiteral("lineBlockDeleted")] = line ? line->blockDeleted : false;
        if (c.sha == "WIP")
        {
            QVariantMap wipDec;
            wipDec[QStringLiteral("name")] = QStringLiteral("WIP");
            wipDec[QStringLiteral("label")] = QStringLiteral("WIP");
            wipDec[QStringLiteral("bgColor")] = QStringLiteral("#78350F");
            wipDec[QStringLiteral("borderColor")] = QStringLiteral("#F59E0B");
            wipDec[QStringLiteral("fgColor")] = QStringLiteral("#FDE68A");
            map[QStringLiteral("structuredDecorations")] = QVariantList{wipDec};
        }
        return map;
    }

    QString CommitHistoryListModel::findTargetBranchAt(int index, const QString& excludeBranch) const
    {
        const QStringList targets = targetBranchesAt(index, excludeBranch);
        return targets.isEmpty() ? QString() : targets.constFirst();
    }

    QStringList CommitHistoryListModel::targetBranchesAt(int index, const QString& excludeBranch) const
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_commits.size())
        {
            return {};
        }
        const auto& c = m_commits[static_cast<std::size_t>(index)];
        if (c.sha == "WIP" || c.refDecorations.empty())
        {
            return {};
        }

        const QVariantList decs = computeStructuredDecorations(c.refDecorations, m_knownRemotes);
        QStringList locals;
        QStringList remotes;
        for (const QVariant& v : decs)
        {
            const QVariantMap d = v.toMap();
            const QString name = d.value(QStringLiteral("name")).toString();
            const QString type = d.value(QStringLiteral("type")).toString();
            if (name.isEmpty() || isSameBranchRef(name, excludeBranch))
            {
                continue;
            }
            if (type == QLatin1String("local") && !locals.contains(name))
            {
                locals.append(name);
            }
            else if (type == QLatin1String("remote") && !remotes.contains(name))
            {
                remotes.append(name);
            }
        }
        return locals + remotes;
    }

    bool CommitHistoryListModel::isRemoteBranchName(const QString& name) const
    {
        const qsizetype slash = name.indexOf(QLatin1Char('/'));
        if (slash <= 0) return false;
        const QString prefix = name.left(slash);
        return m_knownRemotes.isEmpty() ? prefix == QLatin1String("origin") : m_knownRemotes.contains(prefix);
    }

    void CommitHistoryListModel::beginReset()
    {
        if (m_resetDepth++ == 0) beginResetModel();
    }

    void CommitHistoryListModel::endReset()
    {
        if (--m_resetDepth > 0) return;
        endResetModel();
        if (std::exchange(m_pendingMaxLanes, false)) emit maxLanesChanged();
        if (std::exchange(m_pendingColumnWidths, false)) emit preferredColumnWidthsChanged();
        emit filteredCommitsCountChanged();
    }

    void CommitHistoryListModel::notifyMaxLanes()
    {
        if (m_resetDepth > 0) m_pendingMaxLanes = true;
        else emit maxLanesChanged();
    }

    void CommitHistoryListModel::notifyColumnWidths()
    {
        if (m_resetDepth > 0) m_pendingColumnWidths = true;
        else emit preferredColumnWidthsChanged();
    }

    void CommitHistoryListModel::rebuildGraph()
    {
        auto layout = CommitGraphLayoutEngine::buildGraphLayout(m_commits);
        m_graphItems = std::move(layout.items);
        m_maxLanes = layout.maxLanes;
        notifyMaxLanes();
        recomputePreferredColumnWidths();
    }

    void CommitHistoryListModel::recomputePreferredColumnWidths()
    {
        constexpr int kDefaultBranchWidth = 140;
        constexpr int kMinBranchWidth = 110;
        constexpr int kMaxBranchWidth = 480;
        constexpr int kDefaultMessageWidth = 220;
        constexpr int kMinMessageWidth = 140;
        constexpr int kMaxMessageWidth = 1200;

        int nextBranchWidth = kDefaultBranchWidth;
        int nextMessageWidth = kDefaultMessageWidth;

        if (!m_commits.empty())
        {
            const bool hasGui = QGuiApplication::instance() != nullptr;
            QFont badgeFont;
            badgeFont.setPixelSize(11);
            badgeFont.setWeight(QFont::Bold);
            QFont countFont;
            countFont.setPixelSize(10);
            countFont.setWeight(QFont::Medium);
            QFont subjectFont;
            subjectFont.setPixelSize(12);

            const auto measureText = [hasGui](const QString& text, const QFont& font, const double fallbackCharWidth) -> double
            {
                if (text.isEmpty())
                {
                    return 0.0;
                }
                if (hasGui)
                {
                    return QFontMetricsF(font).horizontalAdvance(text);
                }
                return static_cast<double>(text.size()) * fallbackCharWidth;
            };

            int maxRowBranchWidth = 0;
            std::vector<int> messageWidths;
            messageWidths.reserve(m_commits.size());

            for (const auto& c : m_commits)
            {
                const QString subject = QString::fromStdString(c.subject);
                const int msgW = static_cast<int>(std::ceil(measureText(subject, subjectFont, 6.8))) + 16 + 20;
                messageWidths.push_back(msgW);

                if (c.sha == "WIP" || c.refDecorations.empty())
                {
                    continue;
                }

                const QVariantList decs = computeStructuredDecorations(c.refDecorations, m_knownRemotes);
                if (decs.isEmpty())
                {
                    continue;
                }

                // Match CommitGraphRefCell primary selection: prefer HEAD decoration, otherwise first.
                qsizetype primaryIdx = 0;
                for (qsizetype i = 0; i < decs.size(); ++i)
                {
                    if (decs[i].toMap().value(QStringLiteral("isHead")).toBool())
                    {
                        primaryIdx = i;
                        break;
                    }
                }
                const QVariantMap primary = decs[primaryIdx].toMap();
                QString label = primary.value(QStringLiteral("label")).toString();
                if (label.isEmpty())
                {
                    label = primary.value(QStringLiteral("name")).toString();
                }

                // BadgeLabel icon slots: 12px icon + 4px spacing each.
                double iconsW = 0.0;
                if (!primary.value(QStringLiteral("iconName")).toString().isEmpty()) iconsW += 16.0;
                if (!primary.value(QStringLiteral("trailingIconName")).toString().isEmpty()) iconsW += 16.0;
                if (!primary.value(QStringLiteral("secondaryTrailingIconName")).toString().isEmpty()) iconsW += 16.0;

                const int badgeW = std::max(
                    24, static_cast<int>(std::ceil(measureText(label, badgeFont, 6.6) + iconsW)) + 14);

                int moreChipW = 0;
                if (decs.size() > 1)
                {
                    const QString moreText = QStringLiteral("+%1").arg(decs.size() - 1);
                    moreChipW = static_cast<int>(std::ceil(measureText(moreText, badgeFont, 6.6))) + 12 + 4;
                }

                int countAreaW = 0;
                const int branchCount = branchCommitCountForCommit(c);
                if (branchCount > 0)
                {
                    const QString countText =
                        QCoreApplication::translate("CommitGraphRefCell", "%1 commits").arg(branchCount);
                    // pill padding (12) + right connector (10) + spacing/margins (6)
                    countAreaW = static_cast<int>(std::ceil(measureText(countText, countFont, 5.8))) + 12 + 10 + 6;
                }

                // leftMargin (6) + badge + optional +N chip + optional count pill + min connector (8) + breathing room (4)
                const int rowBranchW = 6 + badgeW + moreChipW + countAreaW + 8 + 4;
                if (rowBranchW > maxRowBranchWidth)
                {
                    maxRowBranchWidth = rowBranchW;
                }
            }

            if (maxRowBranchWidth > 0)
            {
                nextBranchWidth = std::clamp(maxRowBranchWidth, kMinBranchWidth, kMaxBranchWidth);
            }

            if (!messageWidths.empty())
            {
                const std::size_t n = messageWidths.size();
                // For fewer than 20 commits a single commit is > 5%, so keep the max;
                // from 20+ commits take the 95th percentile (dropping the longest 5% outliers).
                const std::size_t p95Idx = (n < 20) ? (n - 1) : (((n - 1) * 95) / 100);
                std::nth_element(messageWidths.begin(),
                                 messageWidths.begin() + static_cast<std::ptrdiff_t>(p95Idx),
                                 messageWidths.end());
                nextMessageWidth = std::clamp(messageWidths[p95Idx], kMinMessageWidth, kMaxMessageWidth);
            }
        }

        if (m_preferredBranchColWidth != nextBranchWidth || m_preferredMessageColWidth != nextMessageWidth)
        {
            m_preferredBranchColWidth = nextBranchWidth;
            m_preferredMessageColWidth = nextMessageWidth;
            notifyColumnWidths();
        }
    }

    int CommitHistoryListModel::indexOfSha(const QString& sha) const
    {
        if (sha.isEmpty())
        {
            return -1;
        }
        const std::string needle = sha.toStdString();
        for (std::size_t i = 0; i < m_commits.size(); ++i)
        {
            if (m_commits[i].sha == needle)
            {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

    void CommitHistoryListModel::setSearchFilter(const QString& filter)
    {
        QString trimmed = filter.trimmed();
        if (m_searchFilter == trimmed)
        {
            return;
        }
        beginReset();
        m_searchFilter = trimmed;
        applyWipAndRebuild();
        endReset();
        emit searchFilterChanged(m_searchFilter);
    }

    void CommitHistoryListModel::applyWipAndRebuild()
    {
        indexAvatarsFromCommits();
        m_commits.clear();

        if (m_searchFilter.isEmpty())
        {
            m_commits = m_rawCommits;
        }
        else
        {
            const QString lowerFilter = m_searchFilter.toLower();
            m_commits.reserve(m_rawCommits.size());

            for (const auto& c : m_rawCommits)
            {
                QString subj = QString::fromStdString(c.subject).toLower();
                QString author = QString::fromStdString(c.authorName).toLower();
                QString email = QString::fromStdString(c.authorEmail).toLower();
                QString sha = QString::fromStdString(c.sha).toLower();
                QString shortSha = QString::fromStdString(c.shortSha).toLower();

                if (subj.contains(lowerFilter) ||
                    author.contains(lowerFilter) ||
                    email.contains(lowerFilter) ||
                    sha.startsWith(lowerFilter) ||
                    shortSha.contains(lowerFilter) ||
                    (isStashCommit(c) && extractStashSelector(c.refDecorations).toLower().contains(lowerFilter)))
                {
                    m_commits.push_back(c);
                }
            }
        }

        // Strip Git's internal stash helper commits (index / untracked) and keep only
        // the base commit parent on stash commits so stashes render cleanly like GitKraken.
        {
            std::unordered_set<std::string> stashHelperShas;
            std::unordered_map<std::string, const git::bo::GitCommitLogItem*> currentMap;
            currentMap.reserve(m_commits.size());
            for (const auto& c : m_commits)
            {
                currentMap[c.sha] = &c;
            }
            for (const auto& c : m_commits)
            {
                if (isStashCommit(c) && c.parents.size() > 1)
                {
                    for (std::size_t p = 1; p < c.parents.size(); ++p)
                    {
                        auto it = currentMap.find(c.parents[p]);
                        if (it == currentMap.end() || it->second->refDecorations.empty())
                        {
                            stashHelperShas.insert(c.parents[p]);
                        }
                    }
                }
            }
            if (!stashHelperShas.empty())
            {
                std::erase_if(m_commits, [&stashHelperShas](const git::bo::GitCommitLogItem& c)
                {
                    return stashHelperShas.count(c.sha) > 0;
                });
            }
            for (auto& c : m_commits)
            {
                if (isStashCommit(c) && c.parents.size() > 1)
                {
                    c.parents.resize(1);
                }
            }
        }

        if (m_hasWip)
        {
            bool matchWip = m_searchFilter.isEmpty() ||
                QStringLiteral("wip").contains(m_searchFilter.toLower()) ||
                QCoreApplication::translate("CommitHistoryListModel", "local changes").contains(m_searchFilter.toLower());
            if (matchWip)
            {
                git::bo::GitCommitLogItem wip;
                wip.sha = "WIP";
                wip.shortSha = "WIP";
                wip.subject = QString("// WIP - %1 %2")
                              .arg(m_wipCount)
                              .arg(m_wipCount == 1
                                       ? QCoreApplication::translate("CommitHistoryListModel", "modified file")
                                       : QCoreApplication::translate("CommitHistoryListModel", "modified files"))
                              .toStdString();
                wip.authorName = QCoreApplication::translate("CommitHistoryListModel", "Local changes").toStdString();
                wip.authorEmail = "";
                wip.authorDateIso = QDateTime::currentDateTimeUtc().toString(Qt::ISODate).toStdString();
                wip.committerName = QCoreApplication::translate("CommitHistoryListModel", "Local changes").toStdString();
                wip.committerEmail = "";
                wip.committerDateIso = wip.authorDateIso;
                if (!m_headSha.isEmpty())
                {
                    wip.parents = {m_headSha.toStdString()};
                }
                else
                {
                    for (const auto& c : m_commits)
                    {
                        if (!isStashCommit(c))
                        {
                            wip.parents = {c.sha};
                            break;
                        }
                    }
                }
                m_commits.insert(m_commits.begin(), std::move(wip));
            }
        }
        rebuildGraph();
    }

    void CommitHistoryListModel::setKnownRemotes(QStringList remotes)
    {
        if (m_knownRemotes == remotes)
        {
            return;
        }
        m_knownRemotes = std::move(remotes);
        if (!m_rawCommits.empty() && !m_inferredBranchesExternal)
        {
            computeInferredBranches();
        }
        if (!m_commits.empty())
        {
            recomputePreferredColumnWidths();
            emit dataChanged(index(0, 0),
                             index(static_cast<int>(m_commits.size()) - 1, 0),
                             {StructuredDecorationsRole, InferredBranchRole, InferredBranchColorRole, InferredBranchBgColorRole});
        }
    }

    void CommitHistoryListModel::setCommits(std::vector<gf::git::bo::GitCommitLogItem> commits, bool isFullDag)
    {
        beginReset();
        m_isFullDag = isFullDag;
        m_inferredBranchesExternal = false;
        m_lineHistoryInfo.clear();
        m_rawCommits = std::move(commits);
        m_headSha = findHeadSha(m_rawCommits);
        computeBranchCommitCounts();
        computeInferredBranches();
        applyWipAndRebuild();
        if (m_rawCommits.empty())
        {
            m_rawCommits.shrink_to_fit();
            m_commits.shrink_to_fit();
            m_graphItems.shrink_to_fit();
            m_branchCommitCounts.rehash(0);
            m_inferredBranches.rehash(0);
            m_rawShaToIdx.rehash(0);
            m_rawParentsIdx.shrink_to_fit();
            m_reachableCountCache.rehash(0);
            m_reachableVisitStamp.shrink_to_fit();
        }
        endReset();
        indexAvatarsFromCommits();
        emit totalCommitsCountChanged();
        resolveMissingAvatarsFromGitHub();
    }

    void CommitHistoryListModel::setInferredBranches(std::unordered_map<std::string, InferredBranchInfo> inferred)
    {
        m_inferredBranches = std::move(inferred);
        m_inferredBranchesExternal = true;
        if (!m_commits.empty())
        {
            emit dataChanged(index(0, 0),
                             index(static_cast<int>(m_commits.size()) - 1, 0),
                             {InferredBranchRole, InferredBranchColorRole, InferredBranchBgColorRole});
        }
    }

    void CommitHistoryListModel::setLineHistoryInfo(std::unordered_map<std::string, LineHistoryInfo> info)
    {
        m_lineHistoryInfo = std::move(info);
        if (!m_commits.empty())
        {
            emit dataChanged(index(0, 0),
                             index(static_cast<int>(m_commits.size()) - 1, 0),
                             {LineRangeStartRole, LineRangeEndRole, LineAdditionsRole, LineDeletionsRole,
                              TouchesSelectionRole, HistoryPathRole, LineBlockDeletedRole});
        }
    }

    int CommitHistoryListModel::nextRowTouchingSelection(const int fromRow, const int step) const
    {
        if (step == 0 || m_lineHistoryInfo.empty()) return -1;
        const int direction = step > 0 ? 1 : -1;
        for (int row = fromRow + direction; row >= 0 && row < static_cast<int>(m_commits.size()); row += direction)
        {
            if (const auto* line = lineInfoForCommit(m_commits[static_cast<std::size_t>(row)]); line && line->touchesBlock)
            {
                return row;
            }
        }
        return -1;
    }

    std::vector<std::string> CommitHistoryListModel::commitShas() const
    {
        std::vector<std::string> shas;
        shas.reserve(m_rawCommits.size());
        for (const auto& c : m_rawCommits)
        {
            if (c.sha != "WIP") shas.push_back(c.sha);
        }
        return shas;
    }

    const LineHistoryInfo* CommitHistoryListModel::lineInfoForCommit(const git::bo::GitCommitLogItem& commit) const noexcept
    {
        if (m_lineHistoryInfo.empty()) return nullptr;
        const auto it = m_lineHistoryInfo.find(commit.sha);
        return it == m_lineHistoryInfo.end() ? nullptr : &it->second;
    }

    void CommitHistoryListModel::setWip(bool hasWip, int changedFilesCount)
    {
        if (m_hasWip == hasWip && m_wipCount == changedFilesCount)
        {
            return;
        }
        if (m_hasWip&& hasWip &&!m_commits.empty() && m_commits[0].sha == "WIP")
        {
            m_wipCount = changedFilesCount;
            m_commits[0].subject = QString("// WIP - %1 %2")
                                   .arg(m_wipCount)
                                   .arg(m_wipCount == 1
                                            ? QCoreApplication::translate("CommitHistoryListModel", "modified file")
                                            : QCoreApplication::translate("CommitHistoryListModel", "modified files"))
                                   .toStdString();
            emit dataChanged(index(0, 0), index(0, 0), {SubjectRole});
            return;
        }
        beginReset();
        m_hasWip = hasWip;
        m_wipCount = changedFilesCount;
        applyWipAndRebuild();
        endReset();
    }
} // namespace gf::desktop
