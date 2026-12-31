#pragma once

#include <optional>
#include <string_view>

namespace gf::settings::bo
{
    /// Which repositories are periodically fetched in the background.
    enum class AutoFetchScope
    {
        Off,
        ActiveRepository,
        OpenTabs,
        AllManaged
    };

    inline constexpr AutoFetchScope kDefaultAutoFetchScope = AutoFetchScope::Off;

    /// Persisted value; also the identifier used by the QML layer.
    [[nodiscard]] constexpr std::string_view toCode(const AutoFetchScope scope) noexcept
    {
        switch (scope)
        {
        case AutoFetchScope::Off: return "off";
        case AutoFetchScope::ActiveRepository: return "active_repository";
        case AutoFetchScope::OpenTabs: return "open_tabs";
        case AutoFetchScope::AllManaged: return "all_managed";
        }
        return "off";
    }

    [[nodiscard]] constexpr std::optional<AutoFetchScope> parseAutoFetchScope(const std::string_view code) noexcept
    {
        if (code == "off") return AutoFetchScope::Off;
        if (code == "active_repository") return AutoFetchScope::ActiveRepository;
        if (code == "open_tabs") return AutoFetchScope::OpenTabs;
        if (code == "all_managed") return AutoFetchScope::AllManaged;
        return std::nullopt;
    }
} // namespace gf::settings::bo
