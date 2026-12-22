#include "desktop/viewmodels/commit_history_list_model.hpp"
#include "desktop/services/author_avatar_helper.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

#include <algorithm>
#include <unordered_set>

namespace gf::desktop
{
    namespace
    {
        constexpr const char* kGitEmptyTreeSha = "4b825dc642cb6eb9a060e54bf8d69288fbee4904";

        [[nodiscard]] bool hasBranchDecoration(const std::vector<std::string>& rawDecorations)
        {
            for (const auto& decStd : rawDecorations)
            {
                const QString dec = QString::fromStdString(decStd).trimmed();
                if (dec.isEmpty() ||
                    dec == QLatin1String("origin/HEAD") ||
                    dec.endsWith(QLatin1String("/HEAD")) ||
                    dec == QLatin1String("HEAD") ||
                    CommitGraphLayoutEngine::isStashDecoration(decStd) ||
                    dec.startsWith(QLatin1String("tag: ")))
                {
                    continue;
                }
                return true;
            }
            return false;
        }

        [[nodiscard]] int countReachableFromRoot(const int rootIdx,
                                                 const std::vector<std::vector<int>>& parentsIdx,
                                                 std::vector<std::uint32_t>& visitStamp,
                                                 std::uint32_t& currentStamp,
                                                 std::vector<int>& stack)
        {
            ++currentStamp;
            if (currentStamp == 0)
            {
                std::fill(visitStamp.begin(), visitStamp.end(), 0);
                currentStamp = 1;
            }

            visitStamp[static_cast<std::size_t>(rootIdx)] = currentStamp;
            stack.clear();
            stack.push_back(rootIdx);
            int count = 1;

            while (!stack.empty())
            {
                const int u = stack.back();
                stack.pop_back();
                for (const int pIdx : parentsIdx[static_cast<std::size_t>(u)])
                {
                    if (visitStamp[static_cast<std::size_t>(pIdx)] != currentStamp)
                    {
                        visitStamp[static_cast<std::size_t>(pIdx)] = currentStamp;
                        ++count;
                        stack.push_back(pIdx);
                    }
                }
            }
            return count;
        }
    } // namespace

    bool CommitHistoryListModel::isSelectableCommitRow(const int index) const noexcept
    {
        if (index < 0 || static_cast<std::size_t>(index) >= m_commits.size())
        {
            return false;
        }
        const auto& c = m_commits[static_cast<std::size_t>(index)];
        if (c.sha.empty() || c.sha == "WIP")
        {
            return false;
        }
        if (static_cast<std::size_t>(index) < m_graphItems.size() && m_graphItems[static_cast<std::size_t>(index)].isStash)
        {
            return false;
        }
        return true;
    }

    QString CommitHistoryListModel::inferredBranchForSha(const QString& sha) const
    {
        const auto it = m_inferredBranches.find(sha.toStdString());
        return (it != m_inferredBranches.end()) ? it->second.name : QString{};
    }

    bool CommitHistoryListModel::isOnFirstParentLine(const QString& shaA, const QString& shaB) const
    {
        if (shaA.isEmpty() || shaB.isEmpty()) return false;
        if (shaA == shaB) return true;

        const std::string a = shaA.toStdString();
        const std::string b = shaB.toStdString();

        auto walksFirstParentTo = [&](const std::string& startSha, const std::string& targetSha) -> bool
        {
            const auto startIt = m_rawShaToIdx.find(startSha);
            if (startIt == m_rawShaToIdx.end()) return false;
            int cur = startIt->second;
            const std::size_t maxSteps = m_rawCommits.size() + 1;
            for (std::size_t step = 0; step < maxSteps && cur >= 0 && static_cast<std::size_t>(cur) < m_rawCommits.size(); ++step)
            {
                if (m_rawCommits[static_cast<std::size_t>(cur)].sha == targetSha)
                {
                    return true;
                }
                const auto& parents = m_rawCommits[static_cast<std::size_t>(cur)].parents;
                if (parents.empty()) return false;
                if (parents.front() == targetSha) return true;
                const auto nextIt = m_rawShaToIdx.find(parents.front());
                if (nextIt == m_rawShaToIdx.end()) return false;
                cur = nextIt->second;
            }
            return false;
        };

        return walksFirstParentTo(a, b) || walksFirstParentTo(b, a);
    }

    CommitHistoryListModel::MultiSelectRangeAnalysis
    CommitHistoryListModel::analyzeSelection(const QStringList& shas, const QString& anchorSha) const
    {
        MultiSelectRangeAnalysis out;
        out.referenceBranch = inferredBranchForSha(anchorSha);
        if (shas.isEmpty())
        {
            return out;
        }

        std::unordered_set<std::string> requested;
        requested.reserve(static_cast<std::size_t>(shas.size()));
        for (const QString& s : shas)
        {
            if (!s.isEmpty() && s != QStringLiteral("WIP"))
            {
                requested.insert(s.toStdString());
            }
        }

        for (std::size_t i = 0; i < m_commits.size(); ++i)
        {
            if (!isSelectableCommitRow(static_cast<int>(i))) continue;
            if (requested.contains(m_commits[i].sha))
            {
                out.shas.append(QString::fromStdString(m_commits[i].sha));
            }
        }

        if (out.shas.size() < 2)
        {
            return out;
        }

        bool contiguous = true;
        for (int i = 0; i + 1 < out.shas.size(); ++i)
        {
            const auto it = m_rawShaToIdx.find(out.shas[i].toStdString());
            if (it == m_rawShaToIdx.end())
            {
                contiguous = false;
                break;
            }
            const auto& parents = m_rawCommits[static_cast<std::size_t>(it->second)].parents;
            if (parents.empty() || parents.front() != out.shas[i + 1].toStdString())
            {
                contiguous = false;
                break;
            }
        }

        if (contiguous)
        {
            out.isContiguousRange = true;
            out.headSha = out.shas.front();
            const std::string oldestSha = out.shas.back().toStdString();
            if (const auto it = m_rawShaToIdx.find(oldestSha); it != m_rawShaToIdx.end())
            {
                const auto& oldestParents = m_rawCommits[static_cast<std::size_t>(it->second)].parents;
                if (!oldestParents.empty())
                {
                    out.baseRevision = QString::fromStdString(oldestParents.front());
                }
                else
                {
                    out.baseRevision = QString::fromLatin1(kGitEmptyTreeSha);
                }
            }
            else
            {
                out.baseRevision = out.shas.back() + QStringLiteral("^");
            }
        }

        return out;
    }

    CommitHistoryListModel::MultiSelectRangeAnalysis
    CommitHistoryListModel::resolveRangeSelection(const int anchorIndex,
                                                  const int targetIndex,
                                                  const bool branchOnly) const
    {
        MultiSelectRangeAnalysis out;
        if (!isSelectableCommitRow(anchorIndex) || !isSelectableCommitRow(targetIndex))
        {
            return out;
        }

        const QString anchorSha = QString::fromStdString(m_commits[static_cast<std::size_t>(anchorIndex)].sha);
        const QString targetSha = QString::fromStdString(m_commits[static_cast<std::size_t>(targetIndex)].sha);
        out.referenceBranch = inferredBranchForSha(anchorSha);

        if (anchorIndex == targetIndex)
        {
            out.shas = {anchorSha};
            return out;
        }

        if (branchOnly)
        {
            auto buildFirstParentChain = [&](const std::string& newerSha, const std::string& olderSha) -> QStringList
            {
                QStringList chain;
                const auto startIt = m_rawShaToIdx.find(newerSha);
                if (startIt == m_rawShaToIdx.end()) return chain;

                int cur = startIt->second;
                const std::size_t maxSteps = m_rawCommits.size() + 1;
                for (std::size_t step = 0; step < maxSteps && cur >= 0 && static_cast<std::size_t>(cur) < m_rawCommits.size(); ++step)
                {
                    const auto& c = m_rawCommits[static_cast<std::size_t>(cur)];
                    chain.append(QString::fromStdString(c.sha));
                    if (c.sha == olderSha)
                    {
                        return chain;
                    }
                    if (c.parents.empty())
                    {
                        break;
                    }
                    const auto nextIt = m_rawShaToIdx.find(c.parents.front());
                    if (nextIt == m_rawShaToIdx.end())
                    {
                        break;
                    }
                    cur = nextIt->second;
                }
                return {};
            };

            QStringList chain = buildFirstParentChain(anchorSha.toStdString(), targetSha.toStdString());
            if (chain.isEmpty())
            {
                chain = buildFirstParentChain(targetSha.toStdString(), anchorSha.toStdString());
            }

            if (chain.isEmpty())
            {
                out.shas = {anchorSha};
                out.blockedByBranchScope = true;
                return out;
            }

            return analyzeSelection(chain, anchorSha);
        }

        const int low = std::min(anchorIndex, targetIndex);
        const int high = std::max(anchorIndex, targetIndex);
        QStringList rawRange;
        rawRange.reserve(high - low + 1);
        for (int i = low; i <= high; ++i)
        {
            if (isSelectableCommitRow(i))
            {
                rawRange.append(QString::fromStdString(m_commits[static_cast<std::size_t>(i)].sha));
            }
        }
        return analyzeSelection(rawRange, anchorSha);
    }

    QStringList CommitHistoryListModel::filterCommitsByFirstParentLine(const QStringList& shas,
                                                                       const QString& anchorSha) const
    {
        if (shas.isEmpty() || anchorSha.isEmpty())
        {
            return shas;
        }
        QStringList filtered;
        filtered.reserve(shas.size());
        for (const QString& sha : shas)
        {
            if (isOnFirstParentLine(anchorSha, sha))
            {
                filtered.append(sha);
            }
        }
        if (filtered.isEmpty())
        {
            filtered.append(anchorSha);
        }
        return filtered;
    }

    QString CommitHistoryListModel::cachedAvatarForEmail(const QString& rawEmail)
    {
        return AuthorAvatarHelper::cachedAvatarForEmail(rawEmail);
    }

    void CommitHistoryListModel::cacheAvatarForEmail(const QString& rawEmail, const QString& avatarUrl)
    {
        AuthorAvatarHelper::cacheAvatarForEmail(rawEmail, avatarUrl);
    }

    void CommitHistoryListModel::indexAvatarsFromCommits()
    {
        // Guesses from names and GitHub no-reply addresses only apply without a remote: with one,
        // the avatars come from its server (GitHub no-reply addresses are resolved on the fly).
        if (!m_avatarSource.host.isEmpty())
        {
            return;
        }

        auto tryExtract = [](const QString& rawName, const QString& rawEmail) -> QString
        {
            const QString name = rawName.trimmed();
            const QString email = rawEmail.trimmed().toLower();
            if (email.endsWith(QLatin1String("users.noreply.github.com")))
            {
                const int atIdx = email.indexOf(QLatin1Char('@'));
                if (atIdx > 0)
                {
                    QString userPart = email.left(atIdx);
                    const int plusIdx = userPart.indexOf(QLatin1Char('+'));
                    if (plusIdx >= 0) userPart = userPart.mid(plusIdx + 1);
                    if (!userPart.isEmpty())
                    {
                        return QStringLiteral("https://github.com/%1.png?size=64").arg(userPart);
                    }
                }
            }
            if (!name.isEmpty() && !name.contains(QLatin1Char(' ')) &&
                name.compare(QLatin1String("WIP"), Qt::CaseInsensitive) != 0 &&
                name.compare(QLatin1String("GitHub"), Qt::CaseInsensitive) != 0)
            {
                return QStringLiteral("https://github.com/%1.png?size=64").arg(name);
            }
            return {};
        };

        for (const auto& c : m_rawCommits)
        {
            const QString authorEmail = QString::fromStdString(c.authorEmail).trimmed().toLower();
            const QString authorName = QString::fromStdString(c.authorName).trimmed();
            if (!authorEmail.isEmpty())
            {
                if (const QString url = tryExtract(authorName, authorEmail); !url.isEmpty())
                {
                    AuthorAvatarHelper::cacheAvatarForHost(QString(), authorEmail, url);
                }
            }

            const QString committerEmail = QString::fromStdString(c.committerEmail).trimmed().toLower();
            const QString committerName = QString::fromStdString(c.committerName).trimmed();
            if (!committerEmail.isEmpty() && committerEmail != QLatin1String("noreply@github.com"))
            {
                if (const QString url = tryExtract(committerName, committerEmail); !url.isEmpty())
                {
                    AuthorAvatarHelper::cacheAvatarForHost(QString(), committerEmail, url);
                }
            }
        }
    }

    void CommitHistoryListModel::notifyAvatarsChanged()
    {
        if (!m_commits.empty())
        {
            emit dataChanged(index(0), index(static_cast<int>(m_commits.size()) - 1),
                             {AuthorAvatarUrlRole, CommitterAvatarUrlRole});
        }
    }

    void CommitHistoryListModel::setOnlineAvatarLookup(const bool enabled)
    {
        if (enabled == m_onlineAvatarLookup) return;
        m_onlineAvatarLookup = enabled;
        notifyAvatarsChanged();
        if (enabled) resolveMissingAvatars();
    }

    void CommitHistoryListModel::setAvatarSource(services::RemoteAvatarSource source)
    {
        if (source.host == m_avatarSource.host && source.sameEndpoint(m_avatarSource) &&
            source.tokenStamp == m_avatarSource.tokenStamp &&
            static_cast<bool>(source.requestToken) == static_cast<bool>(m_avatarSource.requestToken))
        {
            return;
        }
        m_avatarSource = std::move(source);
        m_avatarTokenState = m_avatarSource.requestToken ? AvatarTokenState::NotRequested : AvatarTokenState::Ready;
        m_avatarLookupBlocked = false;
        m_avatarLookupsInFlight = 0; // replies of the previous source no longer count
        ++m_avatarSourceGeneration;
        AuthorAvatarHelper::setAvatarHost(m_avatarSource.host);
        indexAvatarsFromCommits();
        notifyAvatarsChanged();
        resolveMissingAvatars();
    }

    void CommitHistoryListModel::resolveMissingAvatars()
    {
        // Privacy: commit e-mail addresses (often private or corporate) leave the machine only on opt-in
        if (!m_onlineAvatarLookup || qEnvironmentVariable("QT_QPA_PLATFORM") == QLatin1String("offscreen"))
        {
            return;
        }
        if (m_avatarSource.host.isEmpty())
        {
            resolveMissingAvatarsFromGitHub(); // no remote: search the e-mail on GitHub
        }
        else if (m_avatarSource.isValid())
        {
            resolveMissingAvatarsFromRemote(); // only the remote's own server
        }
    }

    void CommitHistoryListModel::resolveMissingAvatarsFromRemote()
    {
        if (m_avatarLookupBlocked || m_avatarLookupsInFlight > 0)
        {
            return;
        }
        if (m_avatarTokenState == AvatarTokenState::Pending)
        {
            return;
        }
        if (m_avatarTokenState == AvatarTokenState::NotRequested)
        {
            // Decrypting the saved token runs the key derivation off the GUI thread: look up once it is ready
            m_avatarTokenState = AvatarTokenState::Pending;
            QPointer<CommitHistoryListModel> self(this);
            const std::uint64_t generation = m_avatarSourceGeneration;
            m_avatarSource.requestToken([self, generation](const QString& token)
            {
                if (!self || self->m_avatarSourceGeneration != generation) return;
                self->m_avatarSource.token = token;
                self->m_avatarTokenState = AvatarTokenState::Ready;
                self->resolveMissingAvatars();
            });
            return;
        }

        // One lookup per e-mail, through its oldest listed commit: the likeliest to be on the server
        struct Lookup
        {
            QString email;
            QString sha;
            bool committer = false;
        };
        std::vector<Lookup> lookups;
        QSet<QString> seen;
        const QString host = m_avatarSource.host;
        for (auto it = m_rawCommits.rbegin(); it != m_rawCommits.rend(); ++it)
        {
            const auto& c = *it;
            if (c.sha.empty() || c.sha == "WIP" || CommitGraphLayoutEngine::isStashCommit(c))
            {
                continue;
            }
            const QString sha = QString::fromStdString(c.sha);
            for (const bool committer : {false, true})
            {
                if (committer && m_avatarSource.provider == services::AvatarProvider::Bitbucket)
                {
                    continue; // Bitbucket links only the author of a commit to an account
                }
                const QString email = QString::fromStdString(committer ? c.committerEmail : c.authorEmail)
                                          .trimmed().toLower();
                if (email.isEmpty() || email == QLatin1String("noreply@github.com") || seen.contains(email))
                {
                    continue;
                }
                seen.insert(email);
                const QString key = host + QLatin1Char('|') + email;
                if (m_queriedEmails.contains(key) || !AuthorAvatarHelper::cachedAvatarForHost(host, email).isEmpty())
                {
                    continue;
                }
                // GitHub no-reply addresses already name the account
                if (m_avatarSource.provider == services::AvatarProvider::GitHub && host == QLatin1String("github.com") &&
                    email.endsWith(QLatin1String("users.noreply.github.com")))
                {
                    continue;
                }
                lookups.push_back({email, sha, committer});
            }
        }
        if (lookups.empty())
        {
            return;
        }

        // Anonymous API quotas are small (GitHub: 60 requests an hour): spread the lookups over refreshes
        const std::size_t budget = m_avatarSource.token.isEmpty() ? 5 : 25;
        if (lookups.size() > budget)
        {
            // The newest authors (listed first) matter most: keep the end of the oldest-first list
            lookups.erase(lookups.begin(), lookups.end() - static_cast<std::ptrdiff_t>(budget));
        }

        const std::uint64_t generation = m_avatarSourceGeneration;
        const services::AvatarProvider provider = m_avatarSource.provider;
        for (const auto& lookup : lookups)
        {
            const auto request = services::avatarLookupRequest(m_avatarSource, lookup.sha, lookup.email,
                                                               lookup.committer);
            m_queriedEmails.insert(host + QLatin1Char('|') + lookup.email);
            if (!request)
            {
                continue;
            }
            ++m_avatarLookupsInFlight;

            QNetworkReply* reply = m_networkManager.get(*request);
            connect(reply, &QNetworkReply::finished, this,
                    [this, reply, generation, provider, host, lookup]()
            {
                reply->deleteLater();
                const bool current = generation == m_avatarSourceGeneration;
                if (current && --m_avatarLookupsInFlight == 0 && !m_avatarSource.token.isEmpty())
                {
                    // Authenticated quotas are large: go on with the next batch once this one is done
                    QMetaObject::invokeMethod(this, [this]() { resolveMissingAvatars(); }, Qt::QueuedConnection);
                }
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                if (reply->error() != QNetworkReply::NoError)
                {
                    if ((status == 401 || status == 403 || status == 429) && current)
                    {
                        m_avatarLookupBlocked = true;
                    }
                    return;
                }
                const QString avatarUrl = services::avatarUrlFromLookupReply(provider, reply->readAll(), lookup.committer);
                if (avatarUrl.isEmpty())
                {
                    return;
                }
                AuthorAvatarHelper::cacheAvatarForHost(host, lookup.email, avatarUrl);
                if (current)
                {
                    notifyAvatarsChanged();
                }
            });
        }
    }

    void CommitHistoryListModel::resolveMissingAvatarsFromGitHub()
    {
        int queuedCount = 0;
        for (const auto& c : m_rawCommits)
        {
            if (queuedCount >= 5)
            {
                break;
            }
            const QString email = QString::fromStdString(c.authorEmail).trimmed().toLower();
            if (email.isEmpty() ||
                email == QLatin1String("noreply@github.com") ||
                email.endsWith(QLatin1String("users.noreply.github.com")) ||
                !AuthorAvatarHelper::cachedAvatarForHost(QString(), email).isEmpty() ||
                m_queriedEmails.contains(email))
            {
                continue;
            }

            m_queriedEmails.insert(email);
            ++queuedCount;

            const QString encodedEmail = QString::fromLatin1(QUrl::toPercentEncoding(email));
            const QUrl url(
                QStringLiteral("https://api.github.com/search/commits?q=author-email:%1&per_page=1").arg(encodedEmail));
            QNetworkRequest req(url);
            req.setRawHeader("Accept", "application/vnd.github+json");
            req.setRawHeader("User-Agent", "GitFlux-Desktop");
            req.setTransferTimeout(5000);

            QNetworkReply* reply = m_networkManager.get(req);
            connect(reply, &QNetworkReply::finished, this, [this, reply, email]()
            {
                reply->deleteLater();
                if (reply->error() != QNetworkReply::NoError)
                {
                    return;
                }
                const QJsonDocument doc = QJsonDocument::fromJson(reply->readAll());
                if (!doc.isObject())
                {
                    return;
                }
                const QJsonArray items = doc.object().value(QStringLiteral("items")).toArray();
                if (items.isEmpty())
                {
                    return;
                }
                const QJsonObject firstItem = items.at(0).toObject();
                const QJsonObject authorObj = firstItem.value(QStringLiteral("author")).toObject();
                const QString login = authorObj.value(QStringLiteral("login")).toString().trimmed();
                QString avatarUrl = authorObj.value(QStringLiteral("avatar_url")).toString().trimmed();
                if (!login.isEmpty())
                {
                    avatarUrl = QStringLiteral("https://github.com/%1.png?size=64").arg(login);
                }
                if (!avatarUrl.isEmpty())
                {
                    AuthorAvatarHelper::cacheAvatarForHost(QString(), email, avatarUrl);
                    if (m_avatarSource.host.isEmpty())
                    {
                        notifyAvatarsChanged();
                    }
                }
            });
        }
    }

    void CommitHistoryListModel::computeBranchCommitCounts()
    {
        m_branchCommitCounts.clear();
        m_rawShaToIdx.clear();
        m_rawParentsIdx.clear();
        m_reachableCountCache.clear();
        m_reachableVisitStamp.clear();
        m_reachableCurrentStamp = 0;

        if (!m_isFullDag || m_rawCommits.empty())
        {
            return;
        }

        const std::size_t n = m_rawCommits.size();
        m_rawShaToIdx.reserve(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& c = m_rawCommits[i];
            if (!c.sha.empty() && c.sha != "WIP")
            {
                m_rawShaToIdx.try_emplace(c.sha, static_cast<int>(i));
            }
        }

        m_rawParentsIdx.resize(n);
        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& parents = m_rawCommits[i].parents;
            m_rawParentsIdx[i].reserve(parents.size());
            for (const auto& p : parents)
            {
                if (auto it = m_rawShaToIdx.find(p); it != m_rawShaToIdx.end())
                {
                    m_rawParentsIdx[i].push_back(it->second);
                }
            }
        }

        m_reachableVisitStamp.assign(n, 0);
        std::vector<int> stack;
        stack.reserve(std::min<std::size_t>(n, 256));

        for (std::size_t i = 0; i < n; ++i)
        {
            const auto& c = m_rawCommits[i];
            if (c.sha.empty() || c.sha == "WIP" ||
                CommitGraphLayoutEngine::isStashCommit(c) ||
                !hasBranchDecoration(c.refDecorations) ||
                m_branchCommitCounts.contains(c.sha))
            {
                continue;
            }

            const int count = countReachableFromRoot(
                static_cast<int>(i), m_rawParentsIdx, m_reachableVisitStamp, m_reachableCurrentStamp, stack);
            m_branchCommitCounts.emplace(c.sha, count);
        }
    }

    int CommitHistoryListModel::reachableCommitCount(const QString& sha) const
    {
        if (!m_isFullDag || sha.isEmpty() || sha == QLatin1String("WIP") || m_rawParentsIdx.empty())
        {
            return 0;
        }

        const std::string key = sha.toStdString();
        if (const auto it = m_branchCommitCounts.find(key); it != m_branchCommitCounts.end())
        {
            return it->second;
        }
        if (const auto it = m_reachableCountCache.find(key); it != m_reachableCountCache.end())
        {
            return it->second;
        }

        const auto idxIt = m_rawShaToIdx.find(key);
        if (idxIt == m_rawShaToIdx.end())
        {
            return 0;
        }

        const int rootIdx = idxIt->second;
        if (rootIdx < 0 || static_cast<std::size_t>(rootIdx) >= m_rawCommits.size() ||
            CommitGraphLayoutEngine::isStashCommit(m_rawCommits[static_cast<std::size_t>(rootIdx)]))
        {
            return 0;
        }

        std::vector<int> stack;
        stack.reserve(std::min<std::size_t>(m_rawCommits.size(), 256));
        const int count = countReachableFromRoot(
            rootIdx, m_rawParentsIdx, m_reachableVisitStamp, m_reachableCurrentStamp, stack);
        m_reachableCountCache.emplace(key, count);
        return count;
    }

    int CommitHistoryListModel::branchCommitCountForCommit(const git::bo::GitCommitLogItem& commit) const noexcept
    {
        if (!m_isFullDag || commit.sha.empty() || commit.sha == "WIP" ||
            CommitGraphLayoutEngine::isStashCommit(commit))
        {
            return 0;
        }
        if (const auto it = m_branchCommitCounts.find(commit.sha); it != m_branchCommitCounts.end())
        {
            return it->second;
        }
        return 0;
    }

    void CommitHistoryListModel::computeInferredBranches()
    {
        m_inferredBranches = CommitGraphLayoutEngine::computeInferredBranches(m_rawCommits, m_knownRemotes);
    }

    const InferredBranchInfo* CommitHistoryListModel::inferredBranchForCommit(
        const git::bo::GitCommitLogItem& commit) const noexcept
    {
        if (commit.sha.empty() || commit.sha == "WIP" || CommitGraphLayoutEngine::isStashCommit(commit))
        {
            return nullptr;
        }
        if (const auto it = m_inferredBranches.find(commit.sha); it != m_inferredBranches.end())
        {
            return &it->second;
        }
        return nullptr;
    }
} // namespace gf::desktop
