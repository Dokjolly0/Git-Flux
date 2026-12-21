#include "desktop/viewmodels/terminal_session_internal.hpp"

#include "core/modules/terminal/bl/ansi_parser.hpp"
#include "core/modules/terminal/bl/command_line_tokenizer.hpp"
#include "core/shared/utf8_path.hpp"

#include <QDir>
#include <QFileInfo>
#include <QMetaObject>

#include <cctype>
#include <chrono>
#include <mutex>
#include <string_view>
#include <QCoreApplication>

namespace gf::desktop
{
    namespace
    {
        constexpr qsizetype kOutputBatchBytes = 32 * 1024;

        struct TerminalOutputBatch
        {
            int streamKind;
            QByteArray bytes;
        };

        struct PendingTerminalOutput
        {
            std::mutex mutex;
            std::vector<TerminalOutputBatch> batches;
        };

        [[nodiscard]] QString formatDuration(const std::chrono::milliseconds ms)
        {
            if (ms.count() < 1000)
            {
                return QString::number(ms.count()) + QStringLiteral("ms");
            }
            const double sec = static_cast<double>(ms.count()) / 1000.0;
            return QString::number(sec, 'f', sec < 10.0 ? 2 : 1) + QStringLiteral("s");
        }

        [[nodiscard]] bool looksLikeGitCommand(const QString& trimmed)
        {
            const std::string utf8 = trimmed.toStdString();
            const std::string_view sv(utf8);
            char quote = '\0';
            std::size_t segStart = 0;

            auto segmentStartsWithGit = [](std::string_view segment) -> bool
            {
                segment = trimTerminalSv(segment);
                if (segment.empty()) return false;
                std::size_t end = 0;
                while (end < segment.size() &&
                       segment[end] != ' ' && segment[end] != '\t' &&
                       segment[end] != '\r' && segment[end] != '\n')
                {
                    ++end;
                }
                const std::string_view tok = segment.substr(0, end);
                if (tok.size() == 3)
                {
                    return std::tolower(static_cast<unsigned char>(tok[0])) == 'g' &&
                           std::tolower(static_cast<unsigned char>(tok[1])) == 'i' &&
                           std::tolower(static_cast<unsigned char>(tok[2])) == 't';
                }
                if (tok.size() == 7)
                {
                    constexpr std::string_view kGitExe = "git.exe";
                    for (std::size_t i = 0; i < 7; ++i)
                    {
                        if (std::tolower(static_cast<unsigned char>(tok[i])) != kGitExe[i])
                        {
                            return false;
                        }
                    }
                    return true;
                }
                return false;
            };

            for (std::size_t i = 0; i < sv.size(); ++i)
            {
                const char c = sv[i];
                if (quote != '\0')
                {
                    if (c == quote) quote = '\0';
                    continue;
                }
                if (c == '\'' || c == '"')
                {
                    quote = c;
                    continue;
                }
                if (c == ';' || c == '|' || c == '&' || c == '\n' || c == '\r')
                {
                    if (segmentStartsWithGit(sv.substr(segStart, i - segStart)))
                    {
                        return true;
                    }
                    if ((c == '&' || c == '|') && i + 1 < sv.size() && sv[i + 1] == c)
                    {
                        ++i;
                    }
                    segStart = i + 1;
                }
            }
            return segmentStartsWithGit(sv.substr(segStart));
        }
    } // namespace

    void TerminalSessionViewModel::handleBuiltinCd(TerminalTabState& tab, const QString& targetArg, const int headerId)
    {
        QString target = targetArg.trimmed();
        if (target.size() >= 2 &&
            ((target.front() == QLatin1Char('"') && target.back() == QLatin1Char('"')) ||
             (target.front() == QLatin1Char('\'') && target.back() == QLatin1Char('\''))))
        {
            target = target.mid(1, target.size() - 2);
        }

        QString destination;
        if (target.isEmpty() || target == QStringLiteral("~"))
        {
            destination = tab.repoRootPath;
        }
        else if (target == QStringLiteral("-"))
        {
            destination = tab.previousWorkingDir.isEmpty() ? tab.repoRootPath : tab.previousWorkingDir;
        }
        else
        {
            const QDir baseDir(tab.currentWorkingDir);
            destination = QDir::cleanPath(baseDir.filePath(target));
        }

        const QFileInfo info(destination);
        if (info.exists() && info.isDir())
        {
            tab.previousWorkingDir = tab.currentWorkingDir;
            tab.currentWorkingDir = info.canonicalFilePath().isEmpty() ? destination : info.canonicalFilePath();
            tab.outputModel->finishCommandHeader(headerId, 0, QStringLiteral("0ms"), false);
            emit tabsChanged();
            emit activeTabChanged();
        }
        else
        {
            const QString errMsg = QCoreApplication::translate("TerminalSessionViewModel", "cd: directory not found: %1").arg(destination);
            tab.outputModel->appendLine(QStringLiteral("stderr"), errMsg.toHtmlEscaped(), errMsg);
            tab.outputModel->finishCommandHeader(headerId, 1, QStringLiteral("0ms"), false);
        }
        emit outputAppended();
    }

    int TerminalSessionViewModel::prepareExternalCommandHeader(TerminalTabState& tab, const QString& trimmed)
    {
        const QString lower = trimmed.toLower();
        if (lower == QStringLiteral("clear") || lower == QStringLiteral("cls"))
        {
            clearActiveOutput();
            return -1;
        }
        if (lower == QStringLiteral("exit") || lower == QStringLiteral("quit"))
        {
            closeTab(activeTabIndex());
            return -1;
        }

        const int headerId = tab.outputModel->appendCommandHeader(buildPromptPrefix(tab), trimmed);
        emit outputAppended();

        if (lower == QStringLiteral("pwd"))
        {
            const QString p = QDir::toNativeSeparators(tab.currentWorkingDir);
            tab.outputModel->appendLine(QStringLiteral("stdout"), p.toHtmlEscaped(), p);
            tab.outputModel->finishCommandHeader(headerId, 0, QStringLiteral("0ms"), false);
            emit outputAppended();
            return -1;
        }

        if (isBuiltinCdCommand(trimmed.toStdString()))
        {
            handleBuiltinCd(tab, trimmed.mid(2).trimmed(), headerId);
            return -1;
        }

        if (!m_processRunner)
        {
            const QString err = QCoreApplication::translate("TerminalSessionViewModel", "Terminal runner not configured.");
            tab.outputModel->appendLine(QStringLiteral("stderr"), err.toHtmlEscaped(), err);
            tab.outputModel->finishCommandHeader(headerId, 1, QStringLiteral("0ms"), false);
            emit outputAppended();
            return -1;
        }

        return headerId;
    }

    void TerminalSessionViewModel::handleProcessFinished(const int tabId,
                                                         const int headerId,
                                                         const QString& repoPath,
                                                         const bool wasGit,
                                                         const int exitCode,
                                                         const qint64 durationMs,
                                                         const bool cancelled,
                                                         const QString& newWorkingDir)
    {
        bool emitPagerUpdate = false;
        bool shouldEmitOutputAppended = true;
        bool workingDirChanged = false;
        if (auto* t = findTabById(tabId))
        {
            flushPendingBuffers(*t);

            if (!newWorkingDir.isEmpty())
            {
                const QFileInfo dirInfo(newWorkingDir);
                if (dirInfo.exists() && dirInfo.isDir())
                {
                    const QString resolved = dirInfo.canonicalFilePath().isEmpty()
                                                 ? QDir::cleanPath(newWorkingDir)
                                                 : dirInfo.canonicalFilePath();
#ifdef _WIN32
                    constexpr Qt::CaseSensitivity kPathCs = Qt::CaseInsensitive;
#else
                    constexpr Qt::CaseSensitivity kPathCs = Qt::CaseSensitive;
#endif
                    if (QDir::cleanPath(t->currentWorkingDir).compare(resolved, kPathCs) != 0)
                    {
                        t->previousWorkingDir = t->currentWorkingDir;
                        t->currentWorkingDir = resolved;
                        workingDirChanged = true;
                    }
                }
            }

            const bool closedEarly = t->closedPagerEarly;
            const bool effectiveCancelled = cancelled && !closedEarly;
            const int effectiveExitCode = closedEarly ? 0 : exitCode;

            if (t->activeCommandCanPage)
            {
                const int pagedCount = t->pagerModel->count();
                if (!t->pagerActive && !closedEarly && pagedCount <= m_pagerThreshold)
                {
                    t->pagerModel->copyLinesTo(*t->outputModel);
                    t->pagerModel->clear();
                    t->pagerCommand.clear();
                }
                else if (pagedCount > 0)
                {
                    if (!closedEarly && !t->pagerActive)
                    {
                        t->pagerActive = true;
                    }
                    const QString summary = QCoreApplication::translate("TerminalSessionViewModel", "Output in the pager (%1 lines) — use \"Reopen pager\" in the top bar to view it again")
                                                .arg(pagedCount);
                    t->outputModel->appendLine(QStringLiteral("system"), summary.toHtmlEscaped(), summary);
                    shouldEmitOutputAppended = !t->pagerActive;
                }
                t->activeCommandCanPage = false;
                emitPagerUpdate = true;
            }

            if (effectiveCancelled)
            {
                const QString msg = QCoreApplication::translate("TerminalSessionViewModel", "^C (command interrupted)");
                t->outputModel->appendLine(QStringLiteral("system"), msg.toHtmlEscaped(), msg);
            }
            t->outputModel->finishCommandHeader(
                headerId, effectiveExitCode, formatDuration(std::chrono::milliseconds{durationMs}), effectiveCancelled);
            t->isRunning = false;
            t->isPasswordPrompt = false;
            t->activeProcess.reset();
        }
        emit tabsChanged();
        if (workingDirChanged && activeTab() && activeTab()->id == tabId)
        {
            emit activeTabChanged();
        }
        emit runningStateChanged();
        if (emitPagerUpdate)
        {
            emit pagerStateChanged();
        }
        if (shouldEmitOutputAppended)
        {
            emit outputAppended();
        }

        if (wasGit && !repoPath.isEmpty())
        {
            refreshRepoCompletionContext();
            emit gitCommandFinished(repoPath, exitCode);
        }
    }

    void TerminalSessionViewModel::launchExternalCommand(TerminalTabState& tab,
                                                         const int headerId,
                                                         const QString& trimmed)
    {
        const bool canPage = m_pagerEnabled && shouldPaginateCommand(trimmed.toStdString());

        tab.isRunning = true;
        tab.isPasswordPrompt = false;
        tab.activeCommandHeaderId = headerId;
        tab.activeCommandWasGit = looksLikeGitCommand(trimmed);
        tab.activeCommandCanPage = canPage;
        tab.closedPagerEarly = false;
        if (canPage)
        {
            tab.pagerModel->clear();
            tab.pagerCommand = trimmed;
            tab.pagerActive = false;
            emit pagerStateChanged();
        }
        tab.stdoutPending.clear();
        tab.stderrPending.clear();
        tab.stdoutOverwriteLast = false;
        tab.stderrOverwriteLast = false;
        tab.stdoutStyle = {};
        tab.stderrStyle = {};

        emit tabsChanged();
        emit runningStateChanged();

        gf::terminal::bo::TerminalExecutionRequest req;
        req.commandLine = trimmed.toStdString();
        req.workingDirectory = gf::core::utf8ToPath(tab.currentWorkingDir.toStdString());
        req.shellKind = gf::terminal::bo::shellKindFromId(tab.shellId.toStdString());
        req.forceGitColor = true;

        const int tabId = tab.id;
        const QString repoPath = tab.repoRootPath;
        const bool wasGit = tab.activeCommandWasGit;
        auto alive = m_alive;
        auto output = std::make_shared<PendingTerminalOutput>();

        gf::terminal::bo::TerminalExecutionCallbacks callbacks;
        callbacks.onOutput = [this, alive, output, tabId](const gf::terminal::bo::TerminalOutputStream stream,
                                                          const std::string_view chunk)
        {
            if (!alive->load(std::memory_order_acquire) || chunk.empty()) return;
            const int streamInt = (stream == gf::terminal::bo::TerminalOutputStream::Stderr) ? 1 : 0;
            const auto size = static_cast<qsizetype>(chunk.size());
            bool needsDelivery;
            {
                std::scoped_lock lock(output->mutex);
                auto& batches = output->batches;
                needsDelivery = batches.empty();
                if (batches.empty() || batches.back().streamKind != streamInt ||
                    batches.back().bytes.size() + size > kOutputBatchBytes)
                {
                    batches.push_back({streamInt, {}});
                }
                batches.back().bytes.append(chunk.data(), size);
            }
            if (!needsDelivery) return;

            QMetaObject::invokeMethod(this, [this, alive, output, tabId]()
            {
                if (!alive->load(std::memory_order_acquire)) return;
                std::vector<TerminalOutputBatch> batches;
                {
                    std::scoped_lock lock(output->mutex);
                    batches.swap(output->batches);
                }
                if (auto* t = findTabById(tabId))
                {
                    for (const auto& batch : batches)
                    {
                        appendStreamChunk(*t, batch.streamKind, batch.bytes);
                    }
                }
            }, Qt::QueuedConnection);
        };

        callbacks.onFinished = [this, alive, tabId, headerId, repoPath, wasGit](
                                   const gf::terminal::bo::TerminalCommandResult& res)
        {
            if (!alive->load(std::memory_order_acquire)) return;
            const int exitCode = res.exitCode;
            const qint64 durationMs = static_cast<qint64>(res.duration.count());
            const bool cancelled = res.wasCancelled;
            QString newWorkingDir;
            if (!cancelled && res.finalWorkingDirectory && !res.finalWorkingDirectory->empty())
            {
                newWorkingDir = QString::fromStdString(gf::core::pathToUtf8(*res.finalWorkingDirectory));
            }
            QMetaObject::invokeMethod(this, [this, alive, tabId, headerId, repoPath, wasGit,
                                             exitCode, durationMs, cancelled, newWorkingDir = std::move(newWorkingDir)]()
            {
                if (!alive->load(std::memory_order_acquire)) return;
                handleProcessFinished(tabId, headerId, repoPath, wasGit, exitCode, durationMs, cancelled, newWorkingDir);
            }, Qt::QueuedConnection);
        };

        callbacks.onPasswordPromptChanged = [this, alive, tabId](const bool awaitingPassword)
        {
            if (!alive->load(std::memory_order_acquire)) return;
            QMetaObject::invokeMethod(this, [this, alive, tabId, awaitingPassword]()
            {
                if (!alive->load(std::memory_order_acquire)) return;
                if (auto* t = findTabById(tabId); t && t->isRunning && t->isPasswordPrompt != awaitingPassword)
                {
                    t->isPasswordPrompt = awaitingPassword;
                    if (awaitingPassword)
                    {
                        t->inputDraft.clear();
                        t->inputCursorPos = 0;
                    }
                    emit runningStateChanged();
                    if (awaitingPassword && activeTab() == t && m_isVisible)
                    {
                        emit focusInputRequested();
                    }
                }
            }, Qt::QueuedConnection);
        };

        auto started = m_processRunner->start(req, std::move(callbacks));
        if (!started)
        {
            const QString err = QString::fromStdString(started.error());
            tab.outputModel->appendLine(QStringLiteral("stderr"), err.toHtmlEscaped(), err);
            tab.outputModel->finishCommandHeader(headerId, 1, QStringLiteral("0ms"), false);
            tab.isRunning = false;
            tab.activeCommandCanPage = false;
            emit tabsChanged();
            emit runningStateChanged();
            emit outputAppended();
            return;
        }

        tab.activeProcess = std::move(*started);
    }

    bool TerminalSessionViewModel::needsContinuation(const QString& commandLine) const
    {
        using gf::terminal::bo::TerminalShellKind;
        if (!m_smartEnter) return false;
        const auto* tab = activeTab();
        TerminalShellKind kind = tab ? gf::terminal::bo::shellKindFromId(tab->shellId.toStdString())
                                     : TerminalShellKind::Auto;
        if (kind == TerminalShellKind::Auto && m_processRunner)
        {
            // "auto" runs the first available shell
            const auto shells = m_processRunner->availableShells();
            if (!shells.empty()) kind = shells.front().kind;
        }
        return gf::terminal::bl::CommandLineTokenizer::needsContinuation(commandLine.toStdString(), kind);
    }

    void TerminalSessionViewModel::executeCommand(const QString& rawCommandLine)
    {
        // Pasted Windows line ends would reach the shell as stray carriage returns (and break a trailing `\`)
        QString commandLine = rawCommandLine;
        commandLine.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        commandLine.replace(QLatin1Char('\r'), QLatin1Char('\n'));

        dismissCompletions();
        resetHistoryNavigation();

        ensureInitialTabForActiveRepo();
        auto* tab = activeTab();
        if (!tab) return;

        tab->inputDraft.clear();
        tab->inputCursorPos = 0;

        if (tab->isRunning && tab->activeProcess)
        {
            sendStdinLine(commandLine);
            return;
        }

        const QString trimmed = commandLine.trimmed();
        if (trimmed.isEmpty())
        {
            return;
        }

        if (auto* bucket = activeBucket())
        {
            recordHistory(*bucket, commandLine, trimmed, tab->currentWorkingDir);
        }

        const int headerId = prepareExternalCommandHeader(*tab, trimmed);
        if (headerId < 0)
        {
            return;
        }

        launchExternalCommand(*tab, headerId, trimmed);
    }

    void TerminalSessionViewModel::appendStreamChunk(TerminalTabState& tab,
                                                     const int streamKind,
                                                     const QByteArray& utf8Bytes)
    {
        const bool isStderr = (streamKind == 1);
        const bool routeToPager = (!isStderr && tab.activeCommandCanPage);
        if (routeToPager && tab.closedPagerEarly)
        {
            return;
        }

        TerminalOutputListModel* targetModel = routeToPager ? tab.pagerModel.get() : tab.outputModel.get();
        std::string& pending = isStderr ? tab.stderrPending : tab.stdoutPending;
        bool& overwriteLast = isStderr ? tab.stderrOverwriteLast : tab.stdoutOverwriteLast;
        auto& style = isStderr ? tab.stderrStyle : tab.stdoutStyle;
        const QString kindStr = isStderr ? QStringLiteral("stderr") : QStringLiteral("stdout");

        pending.append(utf8Bytes.constData(), static_cast<std::size_t>(utf8Bytes.size()));

        std::vector<TerminalOutputEntry> lines;
        auto collectLine = [&](const gf::terminal::bo::TerminalRenderedLine& rendered)
        {
            QString html = QString::fromStdString(rendered.richHtml);
            QString plain = QString::fromStdString(rendered.plainText);
            if (overwriteLast)
            {
                targetModel->upsertProgressLine(kindStr, html, plain);
            }
            else
            {
                lines.push_back(TerminalOutputEntry{
                    .lineKind = kindStr,
                    .richHtml = std::move(html),
                    .plainText = std::move(plain),
                    .promptPrefix = {},
                    .durationText = {}
                });
            }
        };

        std::size_t pos = 0;
        while (true)
        {
            const std::size_t nl = pending.find('\n', pos);
            if (nl == std::string::npos) break;

            const std::string_view rawLine(pending.data() + pos, nl - pos);
            collectLine(gf::terminal::bl::AnsiParser::parseLine(rawLine, style));
            overwriteLast = false;
            pos = nl + 1;
        }

        if (pos > 0)
        {
            pending.erase(0, pos);
        }

        if (!pending.empty())
        {
            const bool hasCr = (pending.find('\r') != std::string::npos);
            auto previewStyle = style;
            const auto rendered = gf::terminal::bl::AnsiParser::parseLine(pending, previewStyle);
            if (!rendered.plainText.empty())
            {
                collectLine(rendered);
                overwriteLast = true;
            }
            if (hasCr)
            {
                const std::size_t lastCr = pending.rfind('\r');
                if (lastCr != std::string::npos && lastCr + 1 < pending.size())
                {
                    pending.erase(0, lastCr + 1);
                }
                else
                {
                    pending.clear();
                }
            }
        }

        targetModel->appendLines(std::move(lines));

        if (routeToPager)
        {
            if (!tab.pagerActive && tab.pagerModel->count() > m_pagerThreshold)
            {
                tab.pagerActive = true;
            }
            if (tab.pagerActive)
            {
                emit pagerStateChanged();
            }
        }
        else
        {
            emit outputAppended();
        }
    }

    void TerminalSessionViewModel::flushPendingBuffers(TerminalTabState& tab)
    {
        auto flushOne = [&](std::string& pending, bool& overwriteLast,
                            gf::terminal::bo::TerminalTextStyle& style, const QString& kindStr,
                            TerminalOutputListModel* targetModel)
        {
            if (pending.empty() || !targetModel) return;
            const auto rendered = gf::terminal::bl::AnsiParser::parseLine(pending, style);
            const QString html = QString::fromStdString(rendered.richHtml);
            const QString plain = QString::fromStdString(rendered.plainText);
            if (overwriteLast)
            {
                targetModel->upsertProgressLine(kindStr, html, plain);
                overwriteLast = false;
            }
            else
            {
                targetModel->appendLine(kindStr, html, plain);
            }
            pending.clear();
        };

        TerminalOutputListModel* stdoutTarget = (tab.activeCommandCanPage && !tab.closedPagerEarly)
                                                    ? tab.pagerModel.get()
                                                    : tab.outputModel.get();
        flushOne(tab.stdoutPending, tab.stdoutOverwriteLast, tab.stdoutStyle, QStringLiteral("stdout"), stdoutTarget);
        flushOne(tab.stderrPending, tab.stderrOverwriteLast, tab.stderrStyle, QStringLiteral("stderr"), tab.outputModel.get());
    }

    void TerminalSessionViewModel::sendStdinLine(const QString& text)
    {
        auto* tab = activeTab();
        if (!tab || !tab->isRunning || !tab->activeProcess) return;
        tab->inputDraft.clear();
        tab->inputCursorPos = 0;

        const bool isSecret = tab->isPasswordPrompt || tab->activeProcess->isPasswordPrompt();
        const bool echoesStdin = tab->activeProcess->echoesStdin();

        std::string payload = text.toStdString();
        payload.push_back('\n');
        tab->activeProcess->writeStdin(payload);

        if (isSecret)
        {
            volatile char* ptr = payload.data();
            for (std::size_t i = 0; i < payload.size(); ++i)
            {
                ptr[i] = '\0';
            }
        }
        else if (!echoesStdin)
        {
            tab->outputModel->appendLine(QStringLiteral("system"),
                                         (QStringLiteral("› ") + text).toHtmlEscaped(),
                                         QStringLiteral("› ") + text);
            emit outputAppended();
        }
    }

    void TerminalSessionViewModel::interruptRunningCommand()
    {
        auto* tab = activeTab();
        if (!tab || !tab->isRunning || !tab->activeProcess) return;
        tab->activeProcess->terminate();
    }

    void TerminalSessionViewModel::clearActiveOutput()
    {
        auto* tab = activeTab();
        if (!tab || !tab->outputModel) return;
        tab->outputModel->clear();
        if (tab->pagerActive)
        {
            closePager();
        }
    }

    QString TerminalSessionViewModel::copyActiveOutput() const
    {
        const auto* tab = activeTab();
        if (!tab || !tab->outputModel) return {};
        return tab->outputModel->allPlainText();
    }
} // namespace gf::desktop
