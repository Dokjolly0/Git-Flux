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

    /// Everything the view shows for a diff, built off the GUI thread: compact inline & split
    /// rows (syntax highlighting is computed on demand in the models), overview markers,
    /// hunk metadata (hunk cards are materialized lazily only when Hunk view is opened), and
    /// for Markdown, the rendered document.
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
        std::vector<SplitMarkdownRowState> splitMdStates;
        std::vector<HunkMeta> hunkMetas;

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

    /// Blame read and turned into view rows on the worker (highlighting included).
    struct DiffViewModel::BlameFetch
    {
        bool skipped = false;
        bool ok = false;
        QVariantList lines;
        int maxLineLength = 0;
        QString languageName;
        QString languageIcon;
    };
} // namespace gf::desktop
