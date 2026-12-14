#pragma once

#include "core/modules/settings/bo/app_settings.hpp"
#include "core/modules/settings/bo/diff_view_mode.hpp"

#include <optional>
#include <string_view>
#include <vector>

namespace gf::layouts::bo
{
    /// Presentation defaults of the diff viewers. Every field is optional: a workspace or a preset sets only the
    /// fields it overrides and inherits the others. A complete profile (all fields set) comes from the settings.
    struct DiffProfile
    {
        std::optional<settings::bo::DiffViewMode> mode;
        std::optional<int> contextLines; // kDiffContextFullFile (-1) is the whole file
        std::optional<bool> wrapCode;
        std::optional<bool> wrapMarkdown;
        std::optional<bool> markdownPreview;
        std::optional<bool> svgPreview;
        std::optional<bool> sidebarOnRight;

        [[nodiscard]] bool empty() const noexcept
        {
            return !mode && !contextLines && !wrapCode && !wrapMarkdown && !markdownPreview && !svgPreview
                && !sidebarOnRight;
        }

        bool operator==(const DiffProfile&) const = default;
    };

    /// Field identifiers, also used in the stored JSON and in the change lists shown before applying a preset.
    inline constexpr std::string_view kDiffMode = "mode";
    inline constexpr std::string_view kDiffContextLines = "contextLines";
    inline constexpr std::string_view kDiffWrapCode = "wrapCode";
    inline constexpr std::string_view kDiffWrapMarkdown = "wrapMarkdown";
    inline constexpr std::string_view kDiffMarkdownPreview = "markdownPreview";
    inline constexpr std::string_view kDiffSvgPreview = "svgPreview";
    inline constexpr std::string_view kDiffSidebarSide = "sidebarSide";

    /// Each field of `overlay` that is set replaces the one of `base`.
    [[nodiscard]] constexpr DiffProfile resolve(const DiffProfile& base, const DiffProfile& overlay) noexcept
    {
        return {.mode = overlay.mode ? overlay.mode : base.mode,
                .contextLines = overlay.contextLines ? overlay.contextLines : base.contextLines,
                .wrapCode = overlay.wrapCode ? overlay.wrapCode : base.wrapCode,
                .wrapMarkdown = overlay.wrapMarkdown ? overlay.wrapMarkdown : base.wrapMarkdown,
                .markdownPreview = overlay.markdownPreview ? overlay.markdownPreview : base.markdownPreview,
                .svgPreview = overlay.svgPreview ? overlay.svgPreview : base.svgPreview,
                .sidebarOnRight = overlay.sidebarOnRight ? overlay.sidebarOnRight : base.sidebarOnRight};
    }

    /// Fields whose value (or presence) differs between the two profiles.
    [[nodiscard]] inline std::vector<std::string_view> changedFields(const DiffProfile& a, const DiffProfile& b)
    {
        std::vector<std::string_view> result;
        if (a.mode != b.mode) result.push_back(kDiffMode);
        if (a.contextLines != b.contextLines) result.push_back(kDiffContextLines);
        if (a.wrapCode != b.wrapCode) result.push_back(kDiffWrapCode);
        if (a.wrapMarkdown != b.wrapMarkdown) result.push_back(kDiffWrapMarkdown);
        if (a.markdownPreview != b.markdownPreview) result.push_back(kDiffMarkdownPreview);
        if (a.svgPreview != b.svgPreview) result.push_back(kDiffSvgPreview);
        if (a.sidebarOnRight != b.sidebarOnRight) result.push_back(kDiffSidebarSide);
        return result;
    }

    /// Fields that are set in the profile.
    [[nodiscard]] inline std::vector<std::string_view> presentFields(const DiffProfile& profile)
    {
        return changedFields(profile, DiffProfile{});
    }

    /// The complete profile the settings describe.
    [[nodiscard]] constexpr DiffProfile profileFromSettings(const settings::bo::AppSettings& s) noexcept
    {
        return {.mode = s.diffDefaultViewMode,
                .contextLines = s.diffDefaultContextLines,
                .wrapCode = s.diffWrapCode,
                .wrapMarkdown = s.diffWrapMarkdown,
                .markdownPreview = s.diffMarkdownPreview,
                .svgPreview = s.diffSvgPreview,
                .sidebarOnRight = s.diffSidebarOnRight};
    }

    /// Writes the fields that are set into the settings, normalizing them as the setters do.
    constexpr void applyToSettings(const DiffProfile& p, settings::bo::AppSettings& s) noexcept
    {
        if (p.mode) s.diffDefaultViewMode = *p.mode;
        if (p.contextLines) s.diffDefaultContextLines = settings::bo::clampDiffContextLines(*p.contextLines);
        if (p.wrapCode) s.diffWrapCode = *p.wrapCode;
        if (p.wrapMarkdown) s.diffWrapMarkdown = *p.wrapMarkdown;
        if (p.markdownPreview) s.diffMarkdownPreview = *p.markdownPreview;
        if (p.svgPreview) s.diffSvgPreview = *p.svgPreview;
        if (p.sidebarOnRight) s.diffSidebarOnRight = *p.sidebarOnRight;
    }
} // namespace gf::layouts::bo
