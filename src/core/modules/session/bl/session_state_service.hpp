#pragma once

#include "core/modules/session/bo/last_session.hpp"
#include "core/modules/session/bo/session_layout.hpp"
#include "core/modules/settings/ports/settings_store.hpp"

#include <expected>
#include <string>
#include <string_view>

namespace gf::session::bl
{
    struct SessionStateError
    {
        std::string message;
    };

    /// Application state kept between runs: the tabs open at the last exit and the window/panel layout.
    /// Stored as two values of the settings key/value store, in a line-based "key=value" text format that
    /// ignores unknown keys (so later versions can add fields) and never fails on a corrupted value: what
    /// cannot be read falls back to the defaults.
    class SessionStateService
    {
    public:
        explicit SessionStateService(settings::ports::ISettingsStore& store) noexcept;

        /// Empty session when nothing was saved yet.
        [[nodiscard]] std::expected<bo::LastSession, SessionStateError> loadLastSession() const;
        [[nodiscard]] std::expected<void, SessionStateError> saveLastSession(const bo::LastSession& session) const;

        /// Default layout when nothing was saved yet; panel sizes are clamped to their limits.
        [[nodiscard]] std::expected<bo::SessionLayout, SessionStateError> loadLayout() const;
        [[nodiscard]] std::expected<void, SessionStateError> saveLayout(const bo::SessionLayout& layout) const;

        [[nodiscard]] static std::string encode(const bo::LastSession& session);
        [[nodiscard]] static bo::LastSession decodeLastSession(std::string_view text);
        [[nodiscard]] static std::string encode(const bo::SessionLayout& layout);
        [[nodiscard]] static bo::SessionLayout decodeLayout(std::string_view text);

    private:
        settings::ports::ISettingsStore& store_;
    };
} // namespace gf::session::bl
