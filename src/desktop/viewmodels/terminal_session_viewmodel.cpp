#include "desktop/viewmodels/terminal_session_internal.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"

#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/shared/accent_palette.hpp"
#include "core/shared/utf8_path.hpp"

#include <QDir>
#include <QFileInfo>

#include <algorithm>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        [[nodiscard]] std::string makeRepoKey(const QString& repoId, const QString& repoPath)
        {
            if (!repoId.isEmpty()) return repoId.toStdString();
            return repoPath.toStdString();
        }

        [[nodiscard]] bool hasUnclosedQuote(const std::string_view input) noexcept
        {
            char quote = '\0';
            for (const char c : input)
            {
                if (quote != '\0')
                {
                    if (c == quote)
                    {
                        quote = '\0';
                    }
                    continue;
                }
                if (c == '\'' || c == '"')
                {
                    quote = c;
                }
            }
            return quote != '\0';
        }
    } // namespace

    TerminalSessionViewModel::TerminalSessionViewModel(
        gf::terminal::ports::ITerminalProcessRunner* processRunner,
        gf::terminal::bl::GitCatalogService* catalogService,
        gf::git::ports::IGitCommandExecutor* gitExecutor,
        gf::terminal::ports::ITerminalHistoryStore* historyStore,
        QObject* parent)
        : QObject(parent)
        , m_processRunner(processRunner)
        , m_catalogService(catalogService)
        , m_gitExecutor(gitExecutor)
        , m_historyStore(historyStore)
    {
        m_bgPool.setMaxThreadCount(4);
        connect(this, &TerminalSessionViewModel::activeTabChanged,
                this, &TerminalSessionViewModel::activeTabColorChanged);
    }

    TerminalSessionViewModel::~TerminalSessionViewModel()
    {
        m_alive->store(false, std::memory_order_release);

        // Terminate and collect all running processes before waiting
        std::vector<std::shared_ptr<gf::terminal::ports::ITerminalProcessHandle>> runningHandles;
        for (auto& [key, bucket] : m_buckets)
        {
            for (auto& tab : bucket->tabs)
            {
                if (tab->activeProcess)
                {
                    tab->activeProcess->terminate();
                    runningHandles.push_back(std::move(tab->activeProcess));
                }
            }
        }
        // Release handles directly so ~PosixTerminalProcessHandle() runs its grace period + SIGKILL
        // before joining its waiter thread (calling wait() first would hang if a child ignores SIGTERM).
        runningHandles.clear();
        m_bgPool.waitForDone();
    }

    TerminalSessionViewModel::RepoTerminalBucket* TerminalSessionViewModel::activeBucket() noexcept
    {
        if (m_activeRepoKey.empty()) return nullptr;
        const auto it = m_buckets.find(m_activeRepoKey);
        return (it != m_buckets.end()) ? it->second.get() : nullptr;
    }

    const TerminalSessionViewModel::RepoTerminalBucket* TerminalSessionViewModel::activeBucket() const noexcept
    {
        if (m_activeRepoKey.empty()) return nullptr;
        const auto it = m_buckets.find(m_activeRepoKey);
        return (it != m_buckets.end()) ? it->second.get() : nullptr;
    }

    TerminalSessionViewModel::TerminalTabState* TerminalSessionViewModel::activeTab() noexcept
    {
        auto* bucket = activeBucket();
        if (!bucket || bucket->activeTabIndex < 0 ||
            bucket->activeTabIndex >= static_cast<int>(bucket->tabs.size()))
        {
            return nullptr;
        }
        return bucket->tabs[static_cast<std::size_t>(bucket->activeTabIndex)].get();
    }

    const TerminalSessionViewModel::TerminalTabState* TerminalSessionViewModel::activeTab() const noexcept
    {
        const auto* bucket = activeBucket();
        if (!bucket || bucket->activeTabIndex < 0 ||
            bucket->activeTabIndex >= static_cast<int>(bucket->tabs.size()))
        {
            return nullptr;
        }
        return bucket->tabs[static_cast<std::size_t>(bucket->activeTabIndex)].get();
    }

    TerminalSessionViewModel::TerminalTabState* TerminalSessionViewModel::findTabById(const int tabId) noexcept
    {
        for (auto& [key, bucket] : m_buckets)
        {
            for (auto& tab : bucket->tabs)
            {
                if (tab->id == tabId) return tab.get();
            }
        }
        return nullptr;
    }

    QVariantList TerminalSessionViewModel::tabs() const
    {
        QVariantList list;
        const auto* bucket = activeBucket();
        if (!bucket) return list;

        list.reserve(static_cast<qsizetype>(bucket->tabs.size()));
        for (int i = 0; i < static_cast<int>(bucket->tabs.size()); ++i)
        {
            const auto& tab = bucket->tabs[static_cast<std::size_t>(i)];
            QVariantMap m;
            m[QStringLiteral("id")] = tab->id;
            m[QStringLiteral("index")] = i;
            m[QStringLiteral("title")] = tab->title;
            m[QStringLiteral("isRunning")] = tab->isRunning;
            m[QStringLiteral("shellId")] = tab->shellId;
            m[QStringLiteral("accentColor")] = tab->accentColor;
            m[QStringLiteral("workingDir")] = tab->currentWorkingDir;
            m[QStringLiteral("relativeDir")] = formatRelativeDir(*tab);
            list.append(m);
        }
        return list;
    }

    int TerminalSessionViewModel::activeTabIndex() const noexcept
    {
        const auto* bucket = activeBucket();
        return bucket ? bucket->activeTabIndex : -1;
    }

    void TerminalSessionViewModel::setActiveTabIndex(const int index)
    {
        auto* bucket = activeBucket();
        if (!bucket || index < 0 || index >= static_cast<int>(bucket->tabs.size()))
        {
            return;
        }
        if (bucket->activeTabIndex == index)
        {
            return;
        }
        bucket->activeTabIndex = index;
        dismissCompletions();
        emit activeTabChanged();
        emit activeBranchChanged();
        emit pagerStateChanged();
        emit runningStateChanged();
    }

    int TerminalSessionViewModel::activeTabId() const noexcept
    {
        const auto* tab = activeTab();
        return tab ? tab->id : -1;
    }

    QString TerminalSessionViewModel::activeInputDraft() const
    {
        const auto* tab = activeTab();
        return tab ? tab->inputDraft : QString{};
    }

    int TerminalSessionViewModel::activeInputCursorPos() const noexcept
    {
        const auto* tab = activeTab();
        if (!tab) return 0;
        return std::clamp(tab->inputCursorPos, 0, static_cast<int>(tab->inputDraft.size()));
    }

    void TerminalSessionViewModel::setActiveInputDraft(const QString& text, const int cursorPos)
    {
        auto* tab = activeTab();
        if (!tab || tab->isPasswordPrompt) return;
        tab->inputDraft = text;
        const int maxPos = static_cast<int>(text.size());
        tab->inputCursorPos = (cursorPos < 0) ? maxPos : std::clamp(cursorPos, 0, maxPos);
    }

    TerminalOutputListModel* TerminalSessionViewModel::activeOutputModel() const noexcept
    {
        const auto* tab = activeTab();
        return (tab && tab->outputModel) ? tab->outputModel.get() : const_cast<TerminalOutputListModel*>(&m_emptyOutputModel);
    }

    TerminalOutputListModel* TerminalSessionViewModel::activePagerModel() const noexcept
    {
        const auto* tab = activeTab();
        return (tab && tab->pagerModel) ? tab->pagerModel.get() : const_cast<TerminalOutputListModel*>(&m_emptyOutputModel);
    }

    bool TerminalSessionViewModel::isBuiltinCdCommand(const std::string_view commandLine) noexcept
    {
        const std::string_view trimmed = trimTerminalSv(commandLine);
        if (trimmed.size() < 2)
        {
            return false;
        }
        const auto c0 = static_cast<char>(std::tolower(static_cast<unsigned char>(trimmed[0])));
        const auto c1 = static_cast<char>(std::tolower(static_cast<unsigned char>(trimmed[1])));
        if (c0 != 'c' || c1 != 'd')
        {
            return false;
        }
        if (trimmed.size() > 2 && trimmed[2] != ' ' && trimmed[2] != '\t')
        {
            return false;
        }
        if (gf::terminal::bl::CommandLineTokenizer::containsShellOperators(trimmed))
        {
            return false;
        }
        if (hasUnclosedQuote(trimmed))
        {
            return false;
        }
        return true;
    }

    void TerminalSessionViewModel::setIsVisible(const bool visible)
    {
        if (m_isVisible == visible) return;
        m_isVisible = visible;
        if (m_isVisible)
        {
            ensureInitialTabForActiveRepo();
            if (m_catalogService && !m_catalogService->isDiscovered())
            {
                warmUpCatalog();
            }
            refreshRepoCompletionContext();
        }
        else
        {
            dismissCompletions();
        }
        emit visibilityChanged();
    }

    QString TerminalSessionViewModel::defaultShellId() const
    {
        if (!m_processRunner) return {};
        const auto shells = m_processRunner->availableShells();
        if (shells.empty()) return {};
        if (!m_preferredShellId.isEmpty())
        {
            const std::string preferred = m_preferredShellId.toStdString();
            for (const auto& shell : shells)
            {
                if (shell.id == preferred) return m_preferredShellId;
            }
        }
        return QString::fromStdString(shells.front().id);
    }

    void TerminalSessionViewModel::applySettings(const gf::settings::bo::TerminalSettings& settings)
    {
        const auto s = settings.normalized();
        m_preferredShellId = QString::fromStdString(s.defaultShell);
        m_pagerEnabled = s.pagerEnabled;
        m_pagerThreshold = s.pagerThreshold;
        m_inlineSuggestions = s.inlineSuggestions;
        m_smartEnter = s.smartEnter;
        if (!m_inlineSuggestions && m_ghostFromHistory)
        {
            dismissCompletions();
        }

        if (s.scrollbackLines != m_scrollbackLines)
        {
            m_scrollbackLines = s.scrollbackLines;
            for (auto& [key, bucket] : m_buckets)
            {
                for (auto& tab : bucket->tabs)
                {
                    tab->outputModel->setMaxLines(m_scrollbackLines);
                }
            }
        }
        if (s.fontSize != m_fontSize)
        {
            m_fontSize = s.fontSize;
            emit fontSizeChanged();
        }
        setHistoryPersistence(s.historyEnabled, s.historyMaxEntries);
    }

    void TerminalSessionViewModel::setIsMaximized(const bool maximized)
    {
        if (m_isMaximized == maximized) return;
        m_isMaximized = maximized;
        emit maximizedChanged();
    }

    bool TerminalSessionViewModel::isRunning() const noexcept
    {
        const auto* tab = activeTab();
        return tab && tab->isRunning;
    }

    bool TerminalSessionViewModel::isPasswordPrompt() const noexcept
    {
        const auto* tab = activeTab();
        return tab && tab->isRunning && tab->isPasswordPrompt;
    }

    bool TerminalSessionViewModel::anyTabRunning() const noexcept
    {
        for (const auto& [key, bucket] : m_buckets)
        {
            for (const auto& tab : bucket->tabs)
            {
                if (tab->isRunning) return true;
            }
        }
        return false;
    }

    QString TerminalSessionViewModel::activeRepoName() const
    {
        return m_activeRepoName;
    }

    QString TerminalSessionViewModel::activeRepoPath() const
    {
        return m_activeRepoPath;
    }

    QString TerminalSessionViewModel::activeWorkingDir() const
    {
        const auto* tab = activeTab();
        return tab ? tab->currentWorkingDir : m_activeRepoPath;
    }

    QString TerminalSessionViewModel::activeRelativeDir() const
    {
        const auto* tab = activeTab();
        if (!tab) return QStringLiteral("/");
        return formatRelativeDir(*tab);
    }

    QString TerminalSessionViewModel::activeBranch() const
    {
        const auto* tab = activeTab();
        if (tab && !tab->branch.isEmpty()) return tab->branch;
        return m_activeBranch;
    }

    QString TerminalSessionViewModel::activeShellId() const
    {
        const auto* tab = activeTab();
        return tab ? tab->shellId : QStringLiteral("auto");
    }

    QString TerminalSessionViewModel::activeTabColor() const
    {
        const auto* tab = activeTab();
        return tab ? tab->accentColor : QString();
    }

    QStringList TerminalSessionViewModel::tabColorPalette() const
    {
        QStringList out;
        out.reserve(static_cast<qsizetype>(gf::core::kAccentPalette.size()));
        for (const std::string_view hex : gf::core::kAccentPalette)
        {
            out.append(QString::fromUtf8(hex.data(), static_cast<qsizetype>(hex.size())));
        }
        return out;
    }

    QVariantList TerminalSessionViewModel::availableShells() const
    {
        QVariantList out;
        if (!m_processRunner) return out;
        for (const auto& s : m_processRunner->availableShells())
        {
            QVariantMap m;
            m[QStringLiteral("id")] = QString::fromStdString(s.id);
            m[QStringLiteral("displayName")] = QString::fromStdString(s.displayName);
            out.append(m);
        }
        return out;
    }

    void TerminalSessionViewModel::toggleVisible()
    {
        setIsVisible(!m_isVisible);
        if (m_isVisible)
        {
            emit focusInputRequested();
        }
    }

    void TerminalSessionViewModel::setActiveRepository(const QString& repoId,
                                                       const QString& repoName,
                                                       const QString& repoPath,
                                                       const QString& branch)
    {
        const std::string key = makeRepoKey(repoId, repoPath);
        const bool repoChanged = (key != m_activeRepoKey || repoPath != m_activeRepoPath);

        m_activeRepoKey = key;
        m_activeRepoId = repoId;
        m_activeRepoName = repoName;
        m_activeRepoPath = repoPath;
        if (!branch.isEmpty())
        {
            m_activeBranch = branch;
        }
        else if (repoChanged)
        {
            m_activeBranch.clear();
        }

        if (!m_activeRepoKey.empty() && !m_activeRepoPath.isEmpty())
        {
            RepoTerminalBucket& bucket = obtainActiveBucket();
            bucket.repoId = repoId;
            bucket.repoName = repoName;
            bucket.repoPath = repoPath;
            if (!m_activeBranch.isEmpty())
            {
                bucket.branch = m_activeBranch;
                for (auto& tab : bucket.tabs)
                {
                    tab->branch = m_activeBranch;
                }
            }
            if (m_isVisible && bucket.tabs.empty())
            {
                createTab();
            }
        }

        if (repoChanged)
        {
            dismissCompletions();
            if (!m_activeRepoPath.isEmpty() && m_catalogService)
            {
                const std::filesystem::path rp = gf::core::utf8ToPath(m_activeRepoPath.toStdString());
                auto alive = m_alive;
                auto* catalog = m_catalogService;
                m_bgPool.start([this, alive, catalog, rp]()
                {
                    if (!catalog->isDiscovered())
                    {
                        catalog->discoverAllCommands(rp);
                    }
                    else
                    {
                        catalog->refreshAliases(rp);
                    }
                });
            }
            if (m_isVisible)
            {
                refreshRepoCompletionContext();
            }
        }

        emit tabsChanged();
        emit activeTabChanged();
        emit activeBranchChanged();
        emit pagerStateChanged();
        emit runningStateChanged();
    }

    void TerminalSessionViewModel::updateActiveBranch(const QString& repoPath, const QString& branch)
    {
        if (repoPath.isEmpty()) return;
        bool activeBranchDidChange = false;
        for (auto& [key, bucket] : m_buckets)
        {
            if (bucket->repoPath == repoPath)
            {
                if (bucket->branch != branch)
                {
                    bucket->branch = branch;
                    if (key == m_activeRepoKey)
                    {
                        activeBranchDidChange = true;
                    }
                }
                for (auto& tab : bucket->tabs)
                {
                    if (tab->branch != branch)
                    {
                        tab->branch = branch;
                        if (key == m_activeRepoKey)
                        {
                            activeBranchDidChange = true;
                        }
                    }
                }
                if (key == m_activeRepoKey && m_activeBranch != branch)
                {
                    m_activeBranch = branch;
                    activeBranchDidChange = true;
                }
            }
        }
        if (repoPath == m_activeRepoPath && m_activeBranch != branch)
        {
            m_activeBranch = branch;
            activeBranchDidChange = true;
        }
        if (activeBranchDidChange)
        {
            emit activeBranchChanged();
        }
    }

    void TerminalSessionViewModel::closeRepositoryTerminals(const QString& repoId, const QString& repoPath)
    {
        const std::string key = makeRepoKey(repoId, repoPath);
        const auto it = m_buckets.find(key);
        if (it == m_buckets.end()) return;

        for (auto& tab : it->second->tabs)
        {
            if (auto proc = std::move(tab->activeProcess))
            {
                proc->terminate();
                // Let the handle destructor run off the GUI thread (reaches POSIX grace period + SIGKILL)
                m_bgPool.start([h = std::move(proc)]() mutable
                {
                    h.reset();
                });
            }
        }
        m_buckets.erase(it);
        m_repoSnapshots.erase(repoPath.toStdString());

        if (key == m_activeRepoKey)
        {
            m_activeRepoKey.clear();
            m_activeRepoId.clear();
            m_activeRepoName.clear();
            m_activeRepoPath.clear();
            m_activeBranch.clear();
            dismissCompletions();
            emit tabsChanged();
            emit activeTabChanged();
        }
        emit runningStateChanged();
    }

    void TerminalSessionViewModel::closeAllTerminals()
    {
        for (auto& [key, bucket] : m_buckets)
        {
            for (auto& tab : bucket->tabs)
            {
                if (auto proc = std::move(tab->activeProcess))
                {
                    proc->terminate();
                    m_bgPool.start([h = std::move(proc)]() mutable
                    {
                        h.reset();
                    });
                }
            }
        }
        m_buckets.clear();
        m_repoSnapshots.clear();
        m_activeRepoKey.clear();
        m_activeRepoId.clear();
        m_activeRepoName.clear();
        m_activeRepoPath.clear();
        m_activeBranch.clear();
        dismissCompletions();
        emit tabsChanged();
        emit activeTabChanged();
        emit activeBranchChanged();
        emit pagerStateChanged();
        emit runningStateChanged();
    }

    void TerminalSessionViewModel::ensureInitialTabForActiveRepo()
    {
        if (m_activeRepoKey.empty() || m_activeRepoPath.isEmpty()) return;
        if (obtainActiveBucket().tabs.empty())
        {
            createTab();
        }
    }

    TerminalSessionViewModel::RepoTerminalBucket& TerminalSessionViewModel::obtainActiveBucket()
    {
        auto& bucketPtr = m_buckets[m_activeRepoKey];
        if (!bucketPtr)
        {
            bucketPtr = std::make_unique<RepoTerminalBucket>();
            bucketPtr->repoId = m_activeRepoId;
            bucketPtr->repoName = m_activeRepoName;
            bucketPtr->repoPath = m_activeRepoPath;
            bucketPtr->branch = m_activeBranch;
            loadBucketHistory(*bucketPtr);
        }
        return *bucketPtr;
    }

    int TerminalSessionViewModel::createTab(const QString& shellId)
    {
        if (m_activeRepoKey.empty() || m_activeRepoPath.isEmpty())
        {
            return -1;
        }

        RepoTerminalBucket* const bucketPtr = &obtainActiveBucket();

        QString resolvedShell = shellId.isEmpty() ? defaultShellId() : shellId;
        if (resolvedShell.isEmpty())
        {
            resolvedShell = QStringLiteral("auto");
        }

        auto tab = std::make_unique<TerminalTabState>();
        tab->id = m_nextTabId++;
        tab->title = QStringLiteral("Terminal %1").arg(bucketPtr->nextTabNumber++);
        tab->repoRootPath = QDir::cleanPath(m_activeRepoPath);
        tab->repoRootCanonical = QFileInfo(tab->repoRootPath).canonicalFilePath();
        tab->currentWorkingDir = tab->repoRootPath;
        tab->branch = m_activeBranch;
        tab->shellId = resolvedShell;
        tab->outputModel = std::make_unique<TerminalOutputListModel>(nullptr, m_scrollbackLines);
        tab->pagerModel = std::make_unique<TerminalOutputListModel>(
            nullptr, TerminalOutputListModel::kMaxPagerLines, false);

        const QString welcome = QCoreApplication::translate("TerminalSessionViewModel", "GitFlux CLI • Root: %1  (type `git ` for autocompletion of all commands)")
                                    .arg(QDir::toNativeSeparators(tab->repoRootPath));
        tab->outputModel->appendLine(QStringLiteral("system"), welcome.toHtmlEscaped(), welcome);

        const int newIdx = static_cast<int>(bucketPtr->tabs.size());
        bucketPtr->tabs.push_back(std::move(tab));
        bucketPtr->activeTabIndex = newIdx;

        emit tabsChanged();
        emit activeTabChanged();
        emit activeBranchChanged();
        emit pagerStateChanged();
        emit runningStateChanged();
        return newIdx;
    }

    void TerminalSessionViewModel::closeTab(const int index)
    {
        auto* bucket = activeBucket();
        if (!bucket || index < 0 || index >= static_cast<int>(bucket->tabs.size()))
        {
            return;
        }

        if (auto proc = std::move(bucket->tabs[static_cast<std::size_t>(index)]->activeProcess))
        {
            proc->terminate();
            // Offload handle destruction so closing a tab never blocks the GUI thread and always reaches
            // ~PosixTerminalProcessHandle()'s grace period + SIGKILL escalation.
            m_bgPool.start([h = std::move(proc)]() mutable
            {
                h.reset();
            });
        }

        bucket->tabs.erase(bucket->tabs.begin() + index);

        if (bucket->tabs.empty())
        {
            bucket->activeTabIndex = -1;
            setIsVisible(false);
        }
        else if (index < bucket->activeTabIndex)
        {
            --bucket->activeTabIndex;
        }
        else if (bucket->activeTabIndex >= static_cast<int>(bucket->tabs.size()))
        {
            bucket->activeTabIndex = static_cast<int>(bucket->tabs.size()) - 1;
        }

        dismissCompletions();
        emit tabsChanged();
        emit activeTabChanged();
        emit activeBranchChanged();
        emit pagerStateChanged();
        emit runningStateChanged();
    }

    void TerminalSessionViewModel::renameTab(const int index, const QString& newTitle)
    {
        auto* bucket = activeBucket();
        const QString trimmed = newTitle.trimmed();
        if (!bucket || trimmed.isEmpty() || index < 0 || index >= static_cast<int>(bucket->tabs.size()))
        {
            return;
        }
        bucket->tabs[static_cast<std::size_t>(index)]->title = trimmed;
        emit tabsChanged();
    }

    void TerminalSessionViewModel::setTabColor(const int index, const QString& hexColor)
    {
        auto* bucket = activeBucket();
        if (!bucket || index < 0 || index >= static_cast<int>(bucket->tabs.size()))
        {
            return;
        }
        const QString trimmed = hexColor.trimmed();
        if (!gf::core::isValidHexColor(trimmed.toStdString(), true))
        {
            return;
        }
        auto& tab = bucket->tabs[static_cast<std::size_t>(index)];
        if (tab->accentColor.compare(trimmed, Qt::CaseInsensitive) == 0)
        {
            return;
        }
        tab->accentColor = trimmed;
        emit tabsChanged();
        if (index == bucket->activeTabIndex)
        {
            emit activeTabColorChanged();
        }
    }

    void TerminalSessionViewModel::setActiveTabShell(const QString& shellId)
    {
        auto* tab = activeTab();
        if (!tab || shellId.isEmpty() || tab->shellId == shellId) return;
        tab->shellId = shellId;
        emit tabsChanged();
        emit activeTabChanged();
    }

    QString TerminalSessionViewModel::formatRelativeDir(const TerminalTabState& tab) const
    {
        const QString cleanRoot = QDir::cleanPath(tab.repoRootPath);
        const QString cleanCur = QDir::cleanPath(tab.currentWorkingDir);
        if (cleanRoot.isEmpty())
        {
            return QStringLiteral("/");
        }
        const auto tryRelative = [&cleanCur](const QString& root) -> QString
        {
            if (root.isEmpty()) return {};
            if (cleanCur.compare(root, Qt::CaseInsensitive) == 0) return QStringLiteral("/");
            const QString rel = QDir(root).relativeFilePath(cleanCur);
            if (!rel.startsWith(QStringLiteral(".."))) return QStringLiteral("/") + rel;
            return {};
        };

        if (QString direct = tryRelative(cleanRoot); !direct.isEmpty())
        {
            return direct;
        }
        // cd stores canonical paths: compare against the root resolved once at tab creation
        // (macOS /var -> /private/var, Windows 8.3 short names) instead of hitting the disk on every call.
        if (!tab.repoRootCanonical.isEmpty() && tab.repoRootCanonical != cleanRoot)
        {
            if (QString canonical = tryRelative(tab.repoRootCanonical); !canonical.isEmpty())
            {
                return canonical;
            }
        }
        return QDir::toNativeSeparators(cleanCur);
    }

    QString TerminalSessionViewModel::buildPromptPrefix(const TerminalTabState& tab) const
    {
        const QString rel = formatRelativeDir(tab);
        const QString br = tab.branch.isEmpty() ? m_activeBranch : tab.branch;
        QString prefix = m_activeRepoName.isEmpty() ? QFileInfo(tab.repoRootPath).fileName() : m_activeRepoName;
        if (!br.isEmpty())
        {
            prefix += QStringLiteral(" (") + br + QStringLiteral(")");
        }
        if (rel != QStringLiteral("/"))
        {
            prefix += QStringLiteral(" ") + rel;
        }
        prefix += QStringLiteral(" ❯");
        return prefix;
    }

    bool TerminalSessionViewModel::waitForIdle(const int timeoutMs)
    {
        return waitUntilIdleDraining(timeoutMs, [this]()
        {
            return !anyTabRunning() && m_bgPool.activeThreadCount() == 0;
        });
    }
} // namespace gf::desktop
