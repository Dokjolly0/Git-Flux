#include "desktop/viewmodels/diff_viewmodel_internal.hpp"
#include "desktop/services/desktop_viewmodel_utils.hpp"
#include "desktop/services/diff_image_provider.hpp"

#include "core/shared/utf8_path.hpp"
#include "core/modules/git/bl/git_diff_service.hpp"
#include "core/modules/syntax/language_detector.hpp"
#include "core/modules/syntax/syntax_highlighter.hpp"

#include <QCoreApplication>
#include <QStringList>
#include <QVariantMap>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <memory>

namespace gf::desktop
{
    namespace
    {
        constexpr double kDiffRowHeight = 20.0;
        constexpr double kDiffHeaderHeight = 28.0;
        constexpr double kHunkCardHeaderRowHeight = 42.0;
        constexpr double kHunkCardFooterRowHeight = 20.0;
        constexpr double kOverviewResolutionBuckets = 800.0;

        struct OverviewSpan
        {
            double startPx = 0.0;
            double endPx = 0.0;
        };

        void appendOverviewSpan(std::vector<OverviewSpan>& spans, double startPx, double endPx, double mergeGapPx = 0.01)
        {
            if (endPx <= startPx)
            {
                return;
            }
            if (!spans.empty() && (startPx - spans.back().endPx) <= mergeGapPx)
            {
                spans.back().endPx = endPx;
            }
            else
            {
                spans.push_back(OverviewSpan{startPx, endPx});
            }
        }

        QVariantList buildOverviewMarkers(const std::vector<OverviewSpan>& oldSpans,
                                          const std::vector<OverviewSpan>& newSpans,
                                          double totalHeightPx)
        {
            QVariantList result;
            if (totalHeightPx <= 0.0)
            {
                return result;
            }
            // Coalesce sub-pixel spans so even 50,000-line alternating diffs stay bounded to ~800 markers.
            const double minRatioGap = 1.0 / kOverviewResolutionBuckets;
            auto appendMergedSide = [&](const std::vector<OverviewSpan>& spans, const QString& side)
            {
                double curStart = -1.0;
                double curEnd = -1.0;
                auto flush = [&]()
                {
                    if (curStart < 0.0) return;
                    QVariantMap m;
                    m[QStringLiteral("start")] = curStart;
                    m[QStringLiteral("end")] = curEnd;
                    m[QStringLiteral("side")] = side;
                    result.append(m);
                };
                for (const auto& s : spans)
                {
                    const double st = std::clamp(s.startPx / totalHeightPx, 0.0, 1.0);
                    const double en = std::clamp(s.endPx / totalHeightPx, st, 1.0);
                    if (curStart < 0.0)
                    {
                        curStart = st;
                        curEnd = en;
                    }
                    else if ((st - curEnd) <= minRatioGap)
                    {
                        curEnd = std::max(curEnd, en);
                    }
                    else
                    {
                        flush();
                        curStart = st;
                        curEnd = en;
                    }
                }
                flush();
            };
            appendMergedSide(oldSpans, QStringLiteral("old"));
            appendMergedSide(newSpans, QStringLiteral("new"));
            return result;
        }

        QString expandTabsForCopy(const QString& text)
        {
            if (!text.contains(QLatin1Char('\t')))
            {
                return text;
            }
            QString out = text;
            out.replace(QLatin1Char('\t'), QStringLiteral("    "));
            return out;
        }

        template <typename RowLookupFn>
        QString extractRangeText(int rowCount, int startRow, int startCol, int endRow, int endCol, RowLookupFn&& lookup)
        {
            if (rowCount <= 0)
            {
                return {};
            }
            if (startRow > endRow || (startRow == endRow && startCol > endCol))
            {
                std::swap(startRow, endRow);
                std::swap(startCol, endCol);
            }
            startRow = std::clamp(startRow, 0, rowCount - 1);
            endRow = std::clamp(endRow, 0, rowCount - 1);

            if (startRow == endRow)
            {
                const auto textOpt = lookup(startRow);
                if (!textOpt.has_value())
                {
                    return {};
                }
                const QString expanded = expandTabsForCopy(*textOpt);
                const int len = static_cast<int>(expanded.size());
                const int s = std::clamp(startCol, 0, len);
                const int e = std::clamp(endCol, s, len);
                return expanded.mid(s, e - s);
            }

            QStringList lines;
            for (int r = startRow; r <= endRow; ++r)
            {
                const auto textOpt = lookup(r);
                if (!textOpt.has_value())
                {
                    continue;
                }
                const QString expanded = expandTabsForCopy(*textOpt);
                const int len = static_cast<int>(expanded.size());
                if (r == startRow)
                {
                    lines.append(expanded.mid(std::clamp(startCol, 0, len)));
                }
                else if (r == endRow)
                {
                    lines.append(expanded.left(std::clamp(endCol, 0, len)));
                }
                else
                {
                    lines.append(expanded);
                }
            }
            return lines.join(QLatin1Char('\n'));
        }

        inline void fnv1aMixByte(std::uint64_t& hash, const std::uint8_t byte) noexcept
        {
            hash ^= byte;
            hash *= 1099511628211ULL;
        }

        inline void fnv1aMixBytes(std::uint64_t& hash, const std::string_view sv) noexcept
        {
            for (const unsigned char c : sv)
            {
                fnv1aMixByte(hash, c);
            }
            fnv1aMixByte(hash, 0xFFU);
        }

        inline void fnv1aMixInt(std::uint64_t& hash, const int v) noexcept
        {
            const auto u = static_cast<std::uint32_t>(v);
            fnv1aMixByte(hash, static_cast<std::uint8_t>(u & 0xFFU));
            fnv1aMixByte(hash, static_cast<std::uint8_t>((u >> 8U) & 0xFFU));
            fnv1aMixByte(hash, static_cast<std::uint8_t>((u >> 16U) & 0xFFU));
            fnv1aMixByte(hash, static_cast<std::uint8_t>((u >> 24U) & 0xFFU));
        }

        [[nodiscard]] gf::core::syntax::MarkdownLineState advanceMarkdownLineState(
            const gf::git::bo::DiffLine& line,
            const std::vector<gf::core::syntax::MarkdownLineState>* newFileSeedStates,
            gf::core::syntax::MarkdownLineState& oldMdState,
            gf::core::syntax::MarkdownLineState& newMdState) noexcept
        {
            if (line.kind == gf::git::bo::DiffLineKind::Deletion)
            {
                const auto before = oldMdState;
                (void)gf::core::syntax::SyntaxHighlighter::tokenizeMarkdownLine(line.content, oldMdState);
                return before;
            }
            if (newFileSeedStates != nullptr && line.newLineNumber.has_value() && *line.newLineNumber > 0)
            {
                const std::size_t idx = static_cast<std::size_t>(*line.newLineNumber - 1);
                if (idx < newFileSeedStates->size())
                {
                    newMdState = (*newFileSeedStates)[idx];
                }
            }
            const auto before = newMdState;
            (void)gf::core::syntax::SyntaxHighlighter::tokenizeMarkdownLine(line.content, newMdState);
            if (line.kind == gf::git::bo::DiffLineKind::Context)
            {
                oldMdState = newMdState;
            }
            return before;
        }

        void appendHunkSplitRows(const int flatHeaderIdx,
                                 const std::vector<gf::git::bo::DiffLine>& flatLines,
                                 const int firstLineIdx,
                                 const int lineCount,
                                 std::vector<SplitDiffRow>& splitRows,
                                 double& splitY,
                                 std::vector<OverviewSpan>& splitOldSpans,
                                 std::vector<OverviewSpan>& splitNewSpans)
        {
            splitRows.push_back(SplitDiffRow{
                .isHunkHeader = true,
                .leftKind = SplitCellKind::Empty,
                .rightKind = SplitCellKind::Empty,
                .leftFlatIndex = flatHeaderIdx,
                .rightFlatIndex = -1
            });
            splitY += kDiffHeaderHeight;

            std::vector<int> pendingDeletions;
            std::vector<int> pendingAdditions;

            auto flushPending = [&]()
            {
                const std::size_t maxLen = std::max(pendingDeletions.size(), pendingAdditions.size());
                for (std::size_t i = 0; i < maxLen; ++i)
                {
                    SplitDiffRow row{};
                    if (i < pendingDeletions.size())
                    {
                        row.leftKind = SplitCellKind::Deletion;
                        row.leftFlatIndex = pendingDeletions[i];
                        appendOverviewSpan(splitOldSpans, splitY, splitY + kDiffRowHeight);
                    }
                    if (i < pendingAdditions.size())
                    {
                        row.rightKind = SplitCellKind::Addition;
                        row.rightFlatIndex = pendingAdditions[i];
                        appendOverviewSpan(splitNewSpans, splitY, splitY + kDiffRowHeight);
                    }
                    splitRows.push_back(row);
                    splitY += kDiffRowHeight;
                }
                pendingDeletions.clear();
                pendingAdditions.clear();
            };

            for (int i = 0; i < lineCount; ++i)
            {
                const int flatIdx = firstLineIdx + i;
                const auto kind = flatLines[static_cast<std::size_t>(flatIdx)].kind;
                if (kind == gf::git::bo::DiffLineKind::Deletion)
                {
                    pendingDeletions.push_back(flatIdx);
                }
                else if (kind == gf::git::bo::DiffLineKind::Addition)
                {
                    pendingAdditions.push_back(flatIdx);
                }
                else if (kind == gf::git::bo::DiffLineKind::Context)
                {
                    flushPending();
                    splitRows.push_back(SplitDiffRow{
                        .isHunkHeader = false,
                        .leftKind = SplitCellKind::Context,
                        .rightKind = SplitCellKind::Context,
                        .leftFlatIndex = flatIdx,
                        .rightFlatIndex = flatIdx
                    });
                    splitY += kDiffRowHeight;
                }
            }
            flushPending();
        }
    } // namespace

    DiffViewModel::DiffFingerprint
    DiffViewModel::computeDiffFingerprint(const gf::git::bo::FileDiff& diff, const int maxDiffLines) noexcept
    {
        std::uint64_t hash = 14695981039346656037ULL;
        fnv1aMixBytes(hash, diff.oldPath);
        fnv1aMixBytes(hash, diff.newPath);
        fnv1aMixInt(hash, diff.additionsCount);
        fnv1aMixInt(hash, diff.deletionsCount);
        fnv1aMixInt(hash, maxDiffLines);
        fnv1aMixByte(hash, static_cast<std::uint8_t>(
            (diff.isBinary ? 1U : 0U) | (diff.isNewFile ? 2U : 0U) |
            (diff.isDeletedFile ? 4U : 0U) | (diff.isRenamed ? 8U : 0U)));

        std::size_t totalLines = 0;
        for (const auto& hunk : diff.hunks)
        {
            fnv1aMixBytes(hash, hunk.header);
            fnv1aMixInt(hash, hunk.oldStartLine);
            fnv1aMixInt(hash, hunk.oldCount);
            fnv1aMixInt(hash, hunk.newStartLine);
            fnv1aMixInt(hash, hunk.newCount);
            totalLines += hunk.lines.size();
            for (const auto& line : hunk.lines)
            {
                fnv1aMixByte(hash, static_cast<std::uint8_t>(line.kind));
                fnv1aMixInt(hash, line.oldLineNumber.value_or(-1));
                fnv1aMixInt(hash, line.newLineNumber.value_or(-1));
                fnv1aMixBytes(hash, line.content);
            }
        }

        return DiffFingerprint{
            .hash = hash,
            .hunkCount = diff.hunks.size(),
            .totalLineCount = totalLines,
            .additionsCount = diff.additionsCount,
            .deletionsCount = diff.deletionsCount,
            .maxDiffLines = maxDiffLines,
            .isBinary = diff.isBinary,
            .isNewFile = diff.isNewFile,
            .isDeletedFile = diff.isDeletedFile,
            .isRenamed = diff.isRenamed
        };
    }

    DiffViewModel::DiffViewModel(gf::git::bl::GitDiffService& diffService, QObject* parent)
        : QObject(parent)
          , m_diffService(diffService)
          , m_instanceId(DiffImageStore::instance().allocateInstanceId())
          , m_linesModel(this)
          , m_splitModel(&m_linesModel, this)
          , m_hunkModel(&m_linesModel, this)
          , m_blameModel(this)
          , m_readExecutor(std::make_unique<SerialGitExecutor>())
    {
    }

    // m_readExecutor (declared last) is destroyed first and waits for the running read.
    DiffViewModel::~DiffViewModel()
    {
        releaseTemporaryFonts();
        DiffImageStore::instance().clear(m_instanceId);
    }

    void DiffViewModel::setLoading(bool loading)
    {
        if (m_isLoading != loading)
        {
            m_isLoading = loading;
            emit isLoadingChanged();
        }
    }

    void DiffViewModel::setLoadingFilePath(const QString& filePath)
    {
        if (m_loadingFilePath != filePath)
        {
            m_loadingFilePath = filePath;
            emit loadingFilePathChanged();
        }
    }

    void DiffViewModel::cancelPendingBlame()
    {
        m_blameRequest.invalidate();
        if (m_isBlameLoading)
        {
            m_isBlameLoading = false;
            emit blameLoaded();
        }
    }

    bool DiffViewModel::waitForIdle(int timeoutMs)
    {
        return waitUntilIdle(timeoutMs, [this]() { return !m_isLoading && !m_isBlameLoading; });
    }

    void DiffViewModel::setViewMode(const QString& mode)
    {
        if (m_viewMode == mode) return;
        const bool wasBlame = (m_viewMode == QStringLiteral("blame"));
        m_viewMode = mode;

        if (wasBlame && m_viewMode != QStringLiteral("blame"))
        {
            cancelPendingBlame();
            m_blameModel.clear();
        }

        emit viewModeChanged();

        if (m_viewMode == QStringLiteral("blame") && m_blameModel.rowCount() == 0 && !m_filePath.isEmpty())
        {
            loadBlame(m_currentRepoPath, m_currentRevision, m_filePath);
        }
    }

    void DiffViewModel::setContextLines(int lines)
    {
        int normalized = (lines < 0) ? -1 : std::min(lines, 5000);
        if (m_contextLines == normalized) return;
        m_contextLines = normalized;
        if (m_contextLines >= 0)
        {
            m_lastNonFullContextLines = m_contextLines;
        }
        emit contextLinesChanged();
        (void)reloadCurrentDiff();
    }

    void DiffViewModel::setDefaultContextLines(int lines)
    {
        const int normalized = (lines < 0) ? -1 : std::min(lines, 5000);
        if (m_defaultContextLines != normalized)
        {
            m_defaultContextLines = normalized;
            emit diffDefaultsChanged();
        }
        setContextLines(normalized);
    }

    void DiffViewModel::setDefaultViewMode(const QString& mode)
    {
        if (mode != QStringLiteral("inline") && mode != QStringLiteral("split") && mode != QStringLiteral("hunk"))
        {
            return;
        }
        setViewMode(mode);
    }

    void DiffViewModel::setDefaultWrap(bool wrapCode, bool wrapMarkdown)
    {
        if (m_defaultWrapCode == wrapCode && m_defaultWrapMarkdown == wrapMarkdown) return;
        m_defaultWrapCode = wrapCode;
        m_defaultWrapMarkdown = wrapMarkdown;
        emit diffDefaultsChanged();
    }

    void DiffViewModel::setDefaultMarkdownRendered(bool rendered)
    {
        setMarkdownRendered(rendered);
    }

    void DiffViewModel::setDefaultRichPreviewRendered(bool rendered)
    {
        setRichPreviewRendered(rendered);
    }

    void DiffViewModel::resetContextForTarget(const QString& targetKey)
    {
        if (targetKey == m_contextTargetKey) return;
        m_contextTargetKey = targetKey;
        if (m_defaultContextLines >= 0)
        {
            m_lastNonFullContextLines = m_defaultContextLines;
        }
        if (m_contextLines != m_defaultContextLines)
        {
            m_contextLines = m_defaultContextLines;
            emit contextLinesChanged();
        }
    }

    void DiffViewModel::setMaxDiffLines(int maxLines)
    {
        const int normalized = (maxLines <= 0) ? 0 : std::max(kMinCustomMaxRenderedDiffLines, maxLines);
        if (m_maxDiffLines == normalized) return;
        m_maxDiffLines = normalized;
        emit maxDiffLinesChanged();
        (void)reloadCurrentDiff();
    }

    void DiffViewModel::expandContext(int delta)
    {
        if (m_contextLines < 0 || delta <= 0) return;
        setContextLines(std::min(m_contextLines + delta, 5000));
    }

    void DiffViewModel::toggleFullContext()
    {
        if (m_contextLines < 0)
        {
            setContextLines(m_lastNonFullContextLines > 0 ? m_lastNonFullContextLines
                                                           : (m_defaultContextLines > 0 ? m_defaultContextLines : 10));
        }
        else
        {
            m_lastNonFullContextLines = m_contextLines;
            setContextLines(-1);
        }
    }

    void DiffViewModel::setMarkdownRendered(bool rendered)
    {
        if (m_preferMarkdownRendered == rendered) return;
        m_preferMarkdownRendered = rendered;
        emit markdownRenderedChanged();
    }

    void DiffViewModel::setShowMarkdownRichDiff(bool show)
    {
        if (m_showMarkdownRichDiff == show) return;
        m_showMarkdownRichDiff = show;
        emit showMarkdownRichDiffChanged();
    }

    void DiffViewModel::setRichPreviewRendered(bool rendered)
    {
        if (m_preferRichPreview == rendered) return;
        m_preferRichPreview = rendered;
        emit richPreviewRenderedChanged();
    }

    bool DiffViewModel::reloadCurrentDiff()
    {
        if (m_currentRepoPath.isEmpty() || m_filePath.isEmpty())
        {
            return false;
        }
        if (!m_currentRevision.isEmpty())
        {
            if (m_lastScope.startsWith(QStringLiteral("range:")))
            {
                return loadCommitRangeFileDiff(m_currentRepoPath, m_lastScope.mid(6), m_currentRevision, m_filePath);
            }
            if (isLineRangeDiff())
            {
                const auto bounds = m_lastScope.mid(6).split(QLatin1Char(','));
                if (bounds.size() == 2)
                {
                    return loadCommitLineRangeDiff(m_currentRepoPath, m_currentRevision, m_filePath,
                                                   bounds[0].toInt(), bounds[1].toInt());
                }
            }
            return loadCommitFileDiff(m_currentRepoPath, m_currentRevision, m_filePath);
        }
        const QString scope = m_lastScope.isEmpty() ? QStringLiteral("unstaged") : m_lastScope;
        return loadDiff(m_currentRepoPath, m_filePath, scope);
    }

    std::pair<int, int> DiffViewModel::hunkCodeRows(const int hunkIndex) const
    {
        const auto& rows = m_hunkModel.rows();
        int first = -1;
        int count = 0;
        for (int i = 0; i < static_cast<int>(rows.size()); ++i)
        {
            const auto& row = rows[static_cast<std::size_t>(i)];
            if (row.hunkIndex == hunkIndex && row.type == HunkRowType::CodeLine)
            {
                if (first < 0) first = i;
                ++count;
            }
            else if (first >= 0)
            {
                break;
            }
        }
        return {first, count};
    }

    int DiffViewModel::flatIndexForRow(const QString& target, const int row, const int hunkIndex) const
    {
        if (row < 0) return -1;
        if (target == QLatin1String("inline"))
        {
            return row < static_cast<int>(m_linesModel.flatLines().size()) ? row : -1;
        }
        if (target == QLatin1String("split-left") || target == QLatin1String("split-right"))
        {
            const auto& rows = m_splitModel.rows();
            if (row >= static_cast<int>(rows.size())) return -1;
            const auto& r = rows[static_cast<std::size_t>(row)];
            if (r.isHunkHeader) return -1;
            return target == QLatin1String("split-left") ? r.leftFlatIndex : r.rightFlatIndex;
        }
        if (target == QLatin1String("hunk"))
        {
            int hunkRow = row;
            if (hunkIndex >= 0)
            {
                const auto [first, count] = hunkCodeRows(hunkIndex);
                if (first < 0 || row >= count) return -1;
                hunkRow = first + row;
            }
            const auto& rows = m_hunkModel.rows();
            if (hunkRow >= static_cast<int>(rows.size())) return -1;
            const auto& r = rows[static_cast<std::size_t>(hunkRow)];
            return r.type == HunkRowType::CodeLine ? r.flatIndex : -1;
        }
        return -1;
    }

    void DiffViewModel::setHighlightRange(int startLine, int endLine)
    {
        if (startLine <= 0 || endLine < startLine)
        {
            startLine = 0;
            endLine = 0;
        }
        if (m_highlightStartLine == startLine && m_highlightEndLine == endLine) return;
        m_highlightStartLine = startLine;
        m_highlightEndLine = endLine;
        emit highlightRangeChanged();
    }

    int DiffViewModel::firstHighlightedRow(const QString& viewMode) const
    {
        if (m_highlightStartLine <= 0) return -1;
        const auto& flat = m_linesModel.flatLines();
        // Row -> new line number of that row (or nullopt)
        const auto newLineOf = [&flat](const int flatIndex) -> std::optional<int>
        {
            if (flatIndex < 0 || flatIndex >= static_cast<int>(flat.size())) return std::nullopt;
            return flat[static_cast<std::size_t>(flatIndex)].newLineNumber;
        };
        int rowCount = 0;
        std::function<int(int)> flatAt;
        if (viewMode == QLatin1String("split"))
        {
            rowCount = static_cast<int>(m_splitModel.rows().size());
            flatAt = [this](const int r) { return flatIndexForRow(QStringLiteral("split-right"), r, -1); };
        }
        else if (viewMode == QLatin1String("hunk"))
        {
            rowCount = static_cast<int>(m_hunkModel.rows().size());
            flatAt = [this](const int r) { return flatIndexForRow(QStringLiteral("hunk"), r, -1); };
        }
        else
        {
            rowCount = static_cast<int>(flat.size());
            flatAt = [](const int r) { return r; };
        }
        int nearest = -1; // first row past the block start (the block may have no new lines, e.g. deleted)
        for (int r = 0; r < rowCount; ++r)
        {
            const auto line = newLineOf(flatAt(r));
            if (!line) continue;
            if (*line >= m_highlightStartLine && *line <= m_highlightEndLine) return r;
            if (nearest < 0 && *line > m_highlightEndLine) nearest = r;
        }
        return nearest;
    }

    QVariantMap DiffViewModel::selectionLineRange(const QString& target, int startRow, int endRow,
                                                  const int hunkIndex) const
    {
        const auto failure = [](const QString& error, const QString& message)
        {
            return QVariantMap{{QStringLiteral("error"), error}, {QStringLiteral("message"), message}};
        };
        const auto unsupported = [&failure]()
        {
            return failure(QStringLiteral("unsupported"),
                           QCoreApplication::translate("DiffViewModel", "The history of this selection is not available"));
        };
        const auto noHistory = [&failure]()
        {
            return failure(QStringLiteral("noHistory"),
                           QCoreApplication::translate("DiffViewModel", "These lines have no history yet"));
        };

        if (m_filePath.isEmpty() || m_currentRepoPath.isEmpty() || m_isBinary || isMarkdownRendered() ||
            isRichPreviewRendered())
        {
            return unsupported();
        }
        if (startRow > endRow) std::swap(startRow, endRow);

        const auto result = [this](const QString& path, const int first, const int last, const QString& revision)
        {
            return QVariantMap{{QStringLiteral("path"), path},
                               {QStringLiteral("startLine"), first},
                               {QStringLiteral("endLine"), last},
                               {QStringLiteral("revision"), revision}};
        };

        // Blame: the lines of the file at the blamed commit
        if (target == QLatin1String("blame"))
        {
            if (m_currentRevision.isEmpty()) return unsupported();
            int first = 0;
            int last = 0;
            for (int r = startRow; r <= endRow && r < m_blameModel.rowCount(); ++r)
            {
                const int line = m_blameModel.data(m_blameModel.index(r, 0), BlameLineListModel::LineNumberRole).toInt();
                if (line <= 0) continue;
                first = first == 0 ? line : std::min(first, line);
                last = std::max(last, line);
            }
            if (first == 0) return unsupported();
            return result(m_filePath, first, last, m_currentRevision);
        }

        // New and old line numbers of the selected rows
        const auto& flat = m_linesModel.flatLines();
        int newFirst = 0, newLast = 0, oldFirst = 0, oldLast = 0;
        const auto widen = [](int& first, int& last, const int line)
        {
            first = first == 0 ? line : std::min(first, line);
            last = std::max(last, line);
        };
        for (int r = startRow; r <= endRow; ++r)
        {
            const int fi = flatIndexForRow(target, r, hunkIndex);
            if (fi < 0 || fi >= static_cast<int>(flat.size())) continue;
            const auto& line = flat[static_cast<std::size_t>(fi)];
            if (line.kind == gf::git::bo::DiffLineKind::Header || line.kind == gf::git::bo::DiffLineKind::NoNewline)
            {
                continue;
            }
            if (line.newLineNumber) widen(newFirst, newLast, *line.newLineNumber);
            if (line.oldLineNumber) widen(oldFirst, oldLast, *line.oldLineNumber);
        }
        const bool leftSide = target == QLatin1String("split-left");
        const bool hasNew = !leftSide && newFirst > 0;
        const bool hasOld = oldFirst > 0;
        const QString oldPath = m_oldPath.isEmpty() ? m_filePath : m_oldPath;

        if (m_currentRevision.isEmpty())
        {
            // Working tree. Unstaged: the old side is the index; staged: new = index, old = HEAD.
            if (m_lastScope.compare(QLatin1String("staged"), Qt::CaseInsensitive) == 0)
            {
                if (hasNew) return result(m_filePath, newFirst, newLast, QStringLiteral("INDEX"));
                if (hasOld) return result(oldPath, oldFirst, oldLast, QStringLiteral("HEAD"));
                return noHistory();
            }
            if (m_lastScope.compare(QLatin1String("unstaged"), Qt::CaseInsensitive) == 0 && hasOld)
            {
                return result(m_filePath, oldFirst, oldLast, QStringLiteral("INDEX"));
            }
            return noHistory(); // untracked, or only lines not in the index yet
        }

        if (hasNew) return result(m_filePath, newFirst, newLast, m_currentRevision);
        if (!hasOld) return noHistory();
        if (m_lastScope.startsWith(QLatin1String("range:")))
        {
            constexpr QLatin1String kEmptyTree("4b825dc642cb6eb9a060e54bf8d69288fbee4904");
            const QString base = m_lastScope.mid(6);
            if (base == kEmptyTree) return noHistory();
            return result(oldPath, oldFirst, oldLast, base);
        }
        return result(oldPath, oldFirst, oldLast, m_currentRevision + QLatin1Char('^'));
    }

    bool DiffViewModel::canPartialStage() const noexcept
    {
        if (!m_currentRevision.isEmpty() || m_filePath.isEmpty() || m_currentRepoPath.isEmpty() ||
            m_isBinary || m_isEmpty || m_isTruncated || isLineRangeDiff())
        {
            return false;
        }
        return m_lastScope.compare(QLatin1String("unstaged"), Qt::CaseInsensitive) == 0 ||
               m_lastScope.compare(QLatin1String("staged"), Qt::CaseInsensitive) == 0 ||
               m_lastScope.compare(QLatin1String("untracked"), Qt::CaseInsensitive) == 0;
    }

    QVariantMap DiffViewModel::hunkPatchSelectionForRow(const QString& target, const int headerRow) const
    {
        const auto emptyResult = []()
        {
            return QVariantMap{
                {QStringLiteral("canApply"), false},
                {QStringLiteral("count"), 0},
                {QStringLiteral("oldLineNumbers"), QVariantList{}},
                {QStringLiteral("newLineNumbers"), QVariantList{}}
            };
        };

        if (!canPartialStage() || headerRow < 0)
        {
            return emptyResult();
        }

        const auto& flat = m_linesModel.flatLines();
        int headerFlatIdx = -1;
        if (target == QLatin1String("inline"))
        {
            if (headerRow < static_cast<int>(flat.size()) &&
                flat[static_cast<std::size_t>(headerRow)].kind == gf::git::bo::DiffLineKind::Header)
            {
                headerFlatIdx = headerRow;
            }
        }
        else if (target == QLatin1String("split") || target == QLatin1String("split-left") ||
                 target == QLatin1String("split-right"))
        {
            const auto& rows = m_splitModel.rows();
            if (headerRow < static_cast<int>(rows.size()) && rows[static_cast<std::size_t>(headerRow)].isHunkHeader)
            {
                headerFlatIdx = rows[static_cast<std::size_t>(headerRow)].leftFlatIndex;
            }
        }
        else if (target == QLatin1String("hunk"))
        {
            const auto& rows = m_hunkModel.rows();
            if (headerRow < static_cast<int>(rows.size()) &&
                rows[static_cast<std::size_t>(headerRow)].type == HunkRowType::CardHeader)
            {
                headerFlatIdx = rows[static_cast<std::size_t>(headerRow)].flatIndex;
            }
        }

        if (headerFlatIdx < 0 || headerFlatIdx >= static_cast<int>(flat.size()) ||
            flat[static_cast<std::size_t>(headerFlatIdx)].kind != gf::git::bo::DiffLineKind::Header)
        {
            return emptyResult();
        }

        QVariantList oldLines;
        QVariantList newLines;
        for (std::size_t i = static_cast<std::size_t>(headerFlatIdx) + 1; i < flat.size(); ++i)
        {
            const auto& line = flat[i];
            if (line.kind == gf::git::bo::DiffLineKind::Header) break;
            if (line.kind == gf::git::bo::DiffLineKind::Deletion && line.oldLineNumber && *line.oldLineNumber > 0)
            {
                oldLines.append(*line.oldLineNumber);
            }
            else if (line.kind == gf::git::bo::DiffLineKind::Addition && line.newLineNumber && *line.newLineNumber > 0)
            {
                newLines.append(*line.newLineNumber);
            }
        }

        const int total = static_cast<int>(oldLines.size() + newLines.size());
        return QVariantMap{
            {QStringLiteral("canApply"), total > 0},
            {QStringLiteral("count"), total},
            {QStringLiteral("oldLineNumbers"), oldLines},
            {QStringLiteral("newLineNumbers"), newLines}
        };
    }

    QVariantMap DiffViewModel::linesPatchSelection(const QString& target, int startRow, int endRow,
                                                   const int hunkIndex) const
    {
        const auto emptyResult = []()
        {
            return QVariantMap{
                {QStringLiteral("canApply"), false},
                {QStringLiteral("count"), 0},
                {QStringLiteral("oldLineNumbers"), QVariantList{}},
                {QStringLiteral("newLineNumbers"), QVariantList{}}
            };
        };

        if (!canPartialStage() || startRow < 0 || endRow < 0 || target == QLatin1String("blame"))
        {
            return emptyResult();
        }
        if (startRow > endRow) std::swap(startRow, endRow);

        const auto& flat = m_linesModel.flatLines();
        std::vector<int> oldSeen;
        std::vector<int> newSeen;
        QVariantList oldLines;
        QVariantList newLines;

        const auto addUnique = [](std::vector<int>& seen, QVariantList& list, const int value)
        {
            if (value <= 0) return;
            if (std::ranges::find(seen, value) == seen.end())
            {
                seen.push_back(value);
                list.append(value);
            }
        };

        for (int r = startRow; r <= endRow; ++r)
        {
            const int fi = flatIndexForRow(target, r, hunkIndex);
            if (fi < 0 || fi >= static_cast<int>(flat.size())) continue;
            const auto& line = flat[static_cast<std::size_t>(fi)];
            if (line.kind == gf::git::bo::DiffLineKind::Deletion && line.oldLineNumber)
            {
                addUnique(oldSeen, oldLines, *line.oldLineNumber);
            }
            else if (line.kind == gf::git::bo::DiffLineKind::Addition && line.newLineNumber)
            {
                addUnique(newSeen, newLines, *line.newLineNumber);
            }
        }

        const int total = static_cast<int>(oldLines.size() + newLines.size());
        return QVariantMap{
            {QStringLiteral("canApply"), total > 0},
            {QStringLiteral("count"), total},
            {QStringLiteral("oldLineNumbers"), oldLines},
            {QStringLiteral("newLineNumbers"), newLines}
        };
    }

    QString DiffViewModel::extractSelectedText(const QString& target,
                                               int startRow, int startCol,
                                               int endRow, int endCol,
                                               int hunkIndex) const
    {
        if (target == QStringLiteral("inline"))
        {
            const auto& flat = m_linesModel.flatLines();
            return extractRangeText(static_cast<int>(flat.size()), startRow, startCol, endRow, endCol,
                                    [&flat](int r) -> std::optional<QString>
                                    {
                                        const auto& line = flat[static_cast<std::size_t>(r)];
                                        if (line.kind == gf::git::bo::DiffLineKind::Header)
                                        {
                                            return std::nullopt;
                                        }
                                        return QString::fromStdString(line.content);
                                    });
        }
        if (target == QStringLiteral("split-left") || target == QStringLiteral("split-right"))
        {
            const bool isLeft = (target == QStringLiteral("split-left"));
            return extractRangeText(m_splitModel.rowCount(), startRow, startCol, endRow, endCol,
                                    [this, isLeft](int r) -> std::optional<QString>
                                    {
                                        return m_splitModel.extractCellText(r, isLeft);
                                    });
        }
        if (target == QStringLiteral("hunk"))
        {
            if (hunkIndex >= 0)
            {
                const auto [hunkFirstLineRow, hunkLineCount] = hunkCodeRows(hunkIndex);
                if (hunkFirstLineRow < 0 || hunkLineCount <= 0)
                {
                    return {};
                }
                return extractRangeText(hunkLineCount, startRow, startCol, endRow, endCol,
                                        [this, hunkFirstLineRow](int r) -> std::optional<QString>
                                        {
                                            return m_hunkModel.extractLineText(hunkFirstLineRow + r);
                                        });
            }
            return extractRangeText(m_hunkModel.rowCount(), startRow, startCol, endRow, endCol,
                                    [this](int r) -> std::optional<QString>
                                    {
                                        return m_hunkModel.extractLineText(r);
                                    });
        }
        if (target == QStringLiteral("blame"))
        {
            return extractRangeText(m_blameModel.rowCount(), startRow, startCol, endRow, endCol,
                                    [this](int r) -> std::optional<QString>
                                    {
                                        return m_blameModel.extractLineText(r);
                                    });
        }
        return {};
    }

    void DiffViewModel::prepareFileDiff(const gf::git::bo::FileDiff& diff,
                                        const int maxDiffLines,
                                        const std::vector<gf::core::syntax::MarkdownLineState>* newFileSeedStates,
                                        PreparedDiff& out,
                                        const std::function<bool()>& isCurrent)
    {
        const auto langInfo = gf::core::syntax::LanguageDetector::detect(diff.displayPath());
        out.languageName = QString::fromStdString(langInfo.name);
        out.languageIcon = QString::fromStdString(langInfo.icon);
        out.language = langInfo.language;

        const bool isMd = (langInfo.language == gf::core::syntax::Language::Markdown);
        out.isMarkdown = isMd;
        out.prepared = true;

        const std::size_t lineCap = (maxDiffLines <= 0)
            ? std::numeric_limits<std::size_t>::max()
            : static_cast<std::size_t>(maxDiffLines);

        std::size_t totalAvailableLines = 0;
        for (const auto& h : diff.hunks)
        {
            totalAvailableLines += h.lines.size();
        }
        out.totalDiffLines = static_cast<int>(
            std::min<std::size_t>(totalAvailableLines, static_cast<std::size_t>(std::numeric_limits<int>::max())));

        const std::size_t expectedRows = std::min(totalAvailableLines, lineCap) + diff.hunks.size() + 1;
        out.modelLines.reserve(expectedRows);
        out.splitRows.reserve(expectedRows);
        out.hunkRows.reserve(expectedRows + diff.hunks.size());
        if (isMd)
        {
            out.modelMdStates.reserve(expectedRows);
        }

        std::size_t totalProcessedLines = 0;
        bool truncated = false;
        int hunkIndex = 0;

        std::vector<OverviewSpan> splitOldSpans;
        std::vector<OverviewSpan> splitNewSpans;
        double splitY = 0.0;

        std::vector<OverviewSpan> hunkOldSpans;
        std::vector<OverviewSpan> hunkNewSpans;
        double hunkY = 0.0;

        for (const auto& hunk : diff.hunks)
        {
            if (isCurrent && !isCurrent()) { out.prepared = false; return; }
            if (totalProcessedLines >= lineCap) { truncated = true; break; }

            const int flatHeaderIdx = static_cast<int>(out.modelLines.size());
            out.modelLines.push_back(gf::git::bo::DiffLine{
                .kind = gf::git::bo::DiffLineKind::Header,
                .oldLineNumber = std::nullopt,
                .newLineNumber = std::nullopt,
                .content = hunk.header
            });
            if (isMd)
            {
                out.modelMdStates.push_back(gf::core::syntax::MarkdownLineState{});
            }

            out.hunkRows.push_back(HunkDiffRow{
                .type = HunkRowType::CardHeader,
                .hunkIndex = hunkIndex,
                .flatIndex = flatHeaderIdx
            });
            hunkY += kHunkCardHeaderRowHeight;

            gf::core::syntax::MarkdownLineState oldMdState{};
            gf::core::syntax::MarkdownLineState newMdState{};
            if (isMd && newFileSeedStates != nullptr && hunk.newStartLine > 0)
            {
                const std::size_t seedIdx = static_cast<std::size_t>(hunk.newStartLine - 1);
                if (seedIdx < newFileSeedStates->size())
                {
                    newMdState = (*newFileSeedStates)[seedIdx];
                    oldMdState = (*newFileSeedStates)[seedIdx];
                }
            }

            const int firstLineIdx = static_cast<int>(out.modelLines.size());
            int hunkProcessedCount = 0;

            for (const auto& line : hunk.lines)
            {
                if (isCurrent && (totalProcessedLines & 255U) == 0 && !isCurrent())
                {
                    out.prepared = false;
                    return;
                }
                if (totalProcessedLines >= lineCap) { truncated = true; break; }

                out.maxLineLength = std::max(out.maxLineLength, computeVisualLineLength(line.content));
                const int flatLineIdx = static_cast<int>(out.modelLines.size());
                out.modelLines.push_back(line);
                if (isMd)
                {
                    out.modelMdStates.push_back(
                        advanceMarkdownLineState(line, newFileSeedStates, oldMdState, newMdState));
                }

                out.hunkRows.push_back(HunkDiffRow{
                    .type = HunkRowType::CodeLine,
                    .hunkIndex = hunkIndex,
                    .flatIndex = flatLineIdx
                });
                if (line.kind == gf::git::bo::DiffLineKind::Deletion)
                {
                    appendOverviewSpan(hunkOldSpans, hunkY, hunkY + kDiffRowHeight);
                }
                else if (line.kind == gf::git::bo::DiffLineKind::Addition)
                {
                    appendOverviewSpan(hunkNewSpans, hunkY, hunkY + kDiffRowHeight);
                }
                hunkY += kDiffRowHeight;

                ++hunkProcessedCount;
                ++totalProcessedLines;
            }

            out.hunkRows.push_back(HunkDiffRow{
                .type = HunkRowType::CardFooter,
                .hunkIndex = hunkIndex,
                .flatIndex = -1
            });
            hunkY += kHunkCardFooterRowHeight;

            appendHunkSplitRows(flatHeaderIdx, out.modelLines, firstLineIdx, hunkProcessedCount,
                                out.splitRows, splitY, splitOldSpans, splitNewSpans);
            ++hunkIndex;
        }

        out.hunkCount = hunkIndex;
        out.isTruncated = truncated;
        if (truncated)
        {
            const std::string notice =
                QCoreApplication::translate("DiffViewModel",
                                            "... Diff truncated to %1 lines (change limit in Settings) ...")
                    .arg(maxDiffLines)
                    .toStdString();
            const int noticeIdx = static_cast<int>(out.modelLines.size());
            out.modelLines.push_back(gf::git::bo::DiffLine{
                .kind = gf::git::bo::DiffLineKind::Header,
                .oldLineNumber = std::nullopt,
                .newLineNumber = std::nullopt,
                .content = notice
            });
            if (isMd)
            {
                out.modelMdStates.push_back(gf::core::syntax::MarkdownLineState{});
            }

            out.splitRows.push_back(SplitDiffRow{
                .isHunkHeader = true,
                .leftKind = SplitCellKind::Empty,
                .rightKind = SplitCellKind::Empty,
                .leftFlatIndex = noticeIdx,
                .rightFlatIndex = -1
            });
            splitY += kDiffHeaderHeight;

            out.hunkRows.push_back(HunkDiffRow{
                .type = HunkRowType::CardHeader,
                .hunkIndex = hunkIndex,
                .flatIndex = noticeIdx
            });
            hunkY += kHunkCardHeaderRowHeight;
        }

        std::vector<OverviewSpan> inlineOldSpans;
        std::vector<OverviewSpan> inlineNewSpans;
        double inlineY = 0.0;
        for (const auto& line : out.modelLines)
        {
            const double rowH = (line.kind == gf::git::bo::DiffLineKind::Header) ? kDiffHeaderHeight : kDiffRowHeight;
            if (line.kind == gf::git::bo::DiffLineKind::Deletion) appendOverviewSpan(inlineOldSpans, inlineY, inlineY + rowH);
            else if (line.kind == gf::git::bo::DiffLineKind::Addition) appendOverviewSpan(inlineNewSpans, inlineY, inlineY + rowH);
            inlineY += rowH;
        }

        out.splitOverviewMarkers = buildOverviewMarkers(splitOldSpans, splitNewSpans, splitY);
        out.inlineOverviewMarkers = buildOverviewMarkers(inlineOldSpans, inlineNewSpans, inlineY);
        out.hunkOverviewMarkers = buildOverviewMarkers(hunkOldSpans, hunkNewSpans, hunkY);
    }

    void DiffViewModel::applyPreparedDiff(PreparedDiff& prepared)
    {
        if (prepared.hasMarkdownDocument)
        {
            m_markdownBlocks = std::move(prepared.markdownBlocks);
            m_markdownToc = std::move(prepared.markdownToc);
            m_markdownSource = std::move(prepared.markdownSource);
            m_markdownNotice = std::move(prepared.markdownNotice);
            emit markdownDocumentChanged();
        }

        m_oldPath = std::move(prepared.oldPath);
        m_additionsCount = prepared.additionsCount;
        m_deletionsCount = prepared.deletionsCount;
        m_totalDiffLines = prepared.totalDiffLines;
        m_isTruncated = prepared.isTruncated;
        m_isBinary = prepared.isBinary;
        m_isNewFile = prepared.isNewFile;
        m_isDeletedFile = prepared.isDeletedFile;
        m_isRenamed = prepared.isRenamed;
        m_isEmpty = prepared.isEmpty;
        m_lastFingerprint = prepared.fingerprint;
        m_languageName = std::move(prepared.languageName);
        m_languageIcon = std::move(prepared.languageIcon);

        const bool wasMarkdown = m_isMarkdown;
        m_isMarkdown = prepared.isMarkdown;
        if (!m_isMarkdown)
        {
            m_markdownBlocks.clear();
            m_markdownBlocks.squeeze();
            m_markdownToc.clear();
            m_markdownToc.squeeze();
            m_markdownSource.clear();
            m_markdownSource.squeeze();
            m_markdownNotice.clear();
            if (wasMarkdown) emit markdownDocumentChanged();
        }

        const bool wasRichRendered = isRichPreviewRendered();
        applyPreparedRichPreview(prepared);

        {
            std::error_code ec;
            const auto diskPath = gf::core::utf8ToPath(m_currentRepoPath.toStdString()) /
                                  gf::core::utf8ToPath(m_filePath.toStdString());
            m_canRevealInFileManager = !m_currentRepoPath.isEmpty() && !m_filePath.isEmpty() &&
                                       std::filesystem::exists(diskPath.parent_path(), ec);
        }

        // Order matters: m_linesModel is the backing store referenced by m_splitModel and m_hunkModel.
        m_splitModel.clear();
        m_hunkModel.clear();
        m_linesModel.setRows(std::move(prepared.modelLines), prepared.language, std::move(prepared.modelMdStates));
        m_splitModel.setRows(std::move(prepared.splitRows));
        m_hunkModel.setRows(std::move(prepared.hunkRows), prepared.hunkCount);

        m_blameModel.clear();
        m_maxLineLength = prepared.maxLineLength;
        m_splitOverviewMarkers = std::move(prepared.splitOverviewMarkers);
        m_inlineOverviewMarkers = std::move(prepared.inlineOverviewMarkers);
        m_hunkOverviewMarkers = std::move(prepared.hunkOverviewMarkers);

        emit diffLoaded();
        if (wasMarkdown != m_isMarkdown)
        {
            emit markdownRenderedChanged();
        }
        if (wasRichRendered != isRichPreviewRendered())
        {
            emit richPreviewRenderedChanged();
        }
    }

    void DiffViewModel::clear()
    {
        // Drop the reads still in flight: they belong to what is being cleared.
        m_diffRequest.invalidate();
        m_blameRequest.invalidate();
        setLoadingFilePath({});
        setLoading(false);

        const bool hadMarkdown = m_isMarkdown;
        const bool hadRichRendered = isRichPreviewRendered();
        m_filePath.clear();
        m_oldPath.clear();
        m_languageName.clear();
        m_languageIcon.clear();
        m_currentRepoPath.clear();
        m_currentRevision.clear();
        m_lastScope.clear();
        m_lastFingerprint.reset();
        if (m_highlightStartLine != 0 || m_highlightEndLine != 0)
        {
            m_highlightStartLine = 0;
            m_highlightEndLine = 0;
            emit highlightRangeChanged();
        }
        m_contextTargetKey.clear(); // the next file, even the same one reopened, starts from the default context
        m_additionsCount = 0;
        m_deletionsCount = 0;
        m_totalDiffLines = 0;
        m_isTruncated = false;
        m_isBinary = false;
        m_isNewFile = false;
        m_isDeletedFile = false;
        m_isRenamed = false;
        m_isEmpty = true;
        m_isMarkdown = false;
        m_maxLineLength = 0;
        m_isBlameLoading = false;

        m_splitModel.clear();
        m_hunkModel.clear();
        m_linesModel.clear();
        m_blameModel.clear();
        m_splitOverviewMarkers.clear();
        m_splitOverviewMarkers.squeeze();
        m_inlineOverviewMarkers.clear();
        m_inlineOverviewMarkers.squeeze();
        m_hunkOverviewMarkers.clear();
        m_hunkOverviewMarkers.squeeze();
        m_markdownBlocks.clear();
        m_markdownBlocks.squeeze();
        m_markdownToc.clear();
        m_markdownToc.squeeze();
        m_markdownSource.clear();
        m_markdownSource.squeeze();
        m_markdownNotice.clear();
        clearRichPreviewState();

        emit markdownDocumentChanged();
        if (hadMarkdown)
        {
            emit markdownRenderedChanged();
        }
        if (hadRichRendered)
        {
            emit richPreviewRenderedChanged();
        }
        emit diffLoaded();
    }
} // namespace gf::desktop
