#pragma once

#include "desktop/viewmodels/diff_viewmodel.hpp"

#include <QString>
#include <QVariantList>
#include <cstddef>
#include <expected>
#include <optional>
#include <string>
#include <vector>

namespace gf::desktop
{
    inline constexpr int kDefaultMaxRenderedDiffLines = 5000;
    inline constexpr int kMinCustomMaxRenderedDiffLines = 100;
    inline constexpr int kMaxVisualLineLength = 4096;

    [[nodiscard]] inline int computeVisualLineLength(const std::string& content) noexcept
    {
        int visualLen = 0;
        for (const char c : content)
        {
            visualLen += (c == '\t') ? (4 - (visualLen % 4)) : 1;
            if (visualLen >= kMaxVisualLineLength) return kMaxVisualLineLength;
        }
        return visualLen;
    }

    /// Everything the view shows for a diff, built off the GUI thread:
    /// - Single `modelLines` backing store (zero string duplication across Inline, Split, and Hunk)
    /// - Ultra-compact 12-byte index rows for Split and Hunk views
    /// - Bounded resolution-merged overview markers
    struct DiffViewModel::PreparedDiff
    {
        bool prepared = false;
        QString oldPath;
        int additionsCount = 0;
        int deletionsCount = 0;
        int totalDiffLines = 0;
        bool isTruncated = false;
        bool isBinary = false;
        bool isNewFile = false;
        bool isDeletedFile = false;
        bool isRenamed = false;
        bool isEmpty = true;
        DiffFingerprint fingerprint{};

        QString languageName;
        QString languageIcon;
        gf::core::syntax::Language language = gf::core::syntax::Language::Unknown;
        bool isMarkdown = false;
        int maxLineLength = 0;

        std::vector<gf::git::bo::DiffLine> modelLines;
        std::vector<gf::core::syntax::MarkdownLineState> modelMdStates;
        std::vector<SplitDiffRow> splitRows;
        std::vector<HunkDiffRow> hunkRows;
        int hunkCount = 0;

        QVariantList splitOverviewMarkers;
        QVariantList inlineOverviewMarkers;
        QVariantList hunkOverviewMarkers;

        bool hasMarkdownDocument = false;
        QVariantList markdownBlocks;
        QVariantList markdownToc;
        QString markdownSource;
        QString markdownNotice;

        std::optional<DiffFileInspection> inspection;
    };

    struct DiffViewModel::DiffFetch
    {
        bool skipped = false;
        bool ok = false;
        int maxDiffLines = kDefaultMaxRenderedDiffLines;
        std::optional<std::expected<gf::git::bo::FileDiff, gf::git::ports::GitOpsError>> diff;
        std::optional<std::expected<std::string, gf::git::ports::GitOpsError>> markdownContent;
        std::string deletedNotice;
        std::optional<gf::git::bo::FileBlob> oldBlob;
        std::optional<gf::git::bo::FileBlob> newBlob;
        std::string inspectPath;
        bool inspectedRichFile = false;
        std::optional<DiffFingerprint> comparedFingerprint;
        bool unchanged = false;
        std::optional<PreparedDiff> prepared;
    };

    /// Compact interned blame rows built on the worker thread (syntax highlighting runs on demand in BlameLineListModel).
    struct DiffViewModel::BlameFetch
    {
        bool skipped = false;
        bool ok = false;
        std::vector<BlameCommitMeta> commits;
        std::vector<BlameLineEntry> lines;
        gf::core::syntax::Language language = gf::core::syntax::Language::Unknown;
        std::vector<gf::core::syntax::MarkdownLineState> mdStates;
        int maxLineLength = 0;
        QString languageName;
        QString languageIcon;
    };
} // namespace gf::desktop
