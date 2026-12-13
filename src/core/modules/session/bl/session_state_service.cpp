#include "core/modules/session/bl/session_state_service.hpp"
#include "core/modules/settings/bo/setting_key.hpp"

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>

namespace gf::session::bl
{
    namespace
    {
        namespace keys = settings::bo::keys;
        using repositories::bo::RepositoryId;

        // Format version, written first; a value with a higher version is still read (unknown keys are skipped)
        constexpr std::string_view kFormatVersion = "1";

        /// Calls `onEntry(key, value)` for each "key=value" line; lines without '=' are skipped.
        template <typename Fn>
        void forEachEntry(const std::string_view text, Fn&& onEntry)
        {
            std::size_t start = 0;
            while (start <= text.size())
            {
                std::size_t end = text.find('\n', start);
                if (end == std::string_view::npos)
                {
                    end = text.size();
                }
                std::string_view line = text.substr(start, end - start);
                if (!line.empty() && line.back() == '\r')
                {
                    line.remove_suffix(1);
                }
                if (const auto eq = line.find('='); eq != std::string_view::npos && eq > 0)
                {
                    onEntry(line.substr(0, eq), line.substr(eq + 1));
                }
                start = end + 1;
            }
        }

        /// A value written on one line: ids with a line break could not be read back.
        [[nodiscard]] bool isSingleLine(const std::string_view value) noexcept
        {
            return value.find_first_of("\r\n") == std::string_view::npos;
        }

        void appendEntry(std::string& out, const std::string_view key, const std::string_view value)
        {
            out.append(key);
            out.push_back('=');
            out.append(value);
            out.push_back('\n');
        }

        [[nodiscard]] std::optional<int> parseInt(const std::string_view text) noexcept
        {
            int value = 0;
            const auto [end, ec] = std::from_chars(text.data(), text.data() + text.size(), value);
            if (ec != std::errc{} || end != text.data() + text.size())
            {
                return std::nullopt;
            }
            return value;
        }

        [[nodiscard]] SessionStateError toError(const settings::ports::SettingsStoreError& err)
        {
            return SessionStateError{.message = err.message};
        }
    } // namespace

    SessionStateService::SessionStateService(settings::ports::ISettingsStore& store) noexcept
        : store_(store)
    {
    }

    std::string SessionStateService::encode(const bo::LastSession& session)
    {
        std::string out;
        appendEntry(out, "version", kFormatVersion);
        appendEntry(out, "kind", bo::toCode(session.kind));
        if (!session.sourceId.empty() && isSingleLine(session.sourceId))
        {
            appendEntry(out, "source", session.sourceId);
        }
        if (session.activeRepositoryId && !session.activeRepositoryId->empty()
            && isSingleLine(session.activeRepositoryId->value()))
        {
            appendEntry(out, "active", session.activeRepositoryId->value());
        }
        for (const auto& id : session.openRepositoryIds)
        {
            if (!id.empty() && isSingleLine(id.value()))
            {
                appendEntry(out, "tab", id.value());
            }
        }
        return out;
    }

    bo::LastSession SessionStateService::decodeLastSession(const std::string_view text)
    {
        bo::LastSession session;
        forEachEntry(text, [&session](const std::string_view key, const std::string_view value)
        {
            if (key == "kind")
            {
                session.kind = bo::parseLastSessionKind(value).value_or(bo::LastSessionKind::Single);
            }
            else if (key == "source")
            {
                session.sourceId = std::string(value);
            }
            else if (key == "active" && !value.empty())
            {
                session.activeRepositoryId = RepositoryId{value};
            }
            else if (key == "tab" && !value.empty())
            {
                RepositoryId id{value};
                if (std::ranges::find(session.openRepositoryIds, id) == session.openRepositoryIds.end())
                {
                    session.openRepositoryIds.push_back(std::move(id));
                }
            }
        });

        // A group or workspace session needs its source; without it the tabs come back as single tabs
        if (session.kind != bo::LastSessionKind::Single && session.sourceId.empty())
        {
            session.kind = bo::LastSessionKind::Single;
        }
        if (session.kind == bo::LastSessionKind::Single)
        {
            session.sourceId.clear();
        }
        // The active tab must be one of the tabs
        if (session.activeRepositoryId
            && std::ranges::find(session.openRepositoryIds, *session.activeRepositoryId)
            == session.openRepositoryIds.end())
        {
            session.activeRepositoryId.reset();
        }
        return session;
    }

    std::string SessionStateService::encode(const bo::SessionLayout& layout)
    {
        std::string out;
        appendEntry(out, "version", kFormatVersion);
        if (layout.window.hasSize())
        {
            appendEntry(out, "window.x", std::to_string(layout.window.x));
            appendEntry(out, "window.y", std::to_string(layout.window.y));
            appendEntry(out, "window.width", std::to_string(layout.window.width));
            appendEntry(out, "window.height", std::to_string(layout.window.height));
        }
        appendEntry(out, "window.maximized", layout.window.maximized ? "true" : "false");
        appendEntry(out, "inspector.width", std::to_string(bo::clampInspectorWidth(layout.inspectorWidth)));
        appendEntry(out, "terminal.height", std::to_string(bo::clampTerminalHeight(layout.terminalHeight)));
        appendEntry(out, "terminal.visible", layout.terminalVisible ? "true" : "false");
        appendEntry(out, "terminal.maximized", layout.terminalMaximized ? "true" : "false");
        appendEntry(out, "diff_sidebar.width", std::to_string(bo::clampDiffSidebarWidth(layout.diffSidebarWidth)));
        appendEntry(out, "diff_sidebar.list_permille",
                    std::to_string(bo::clampDiffSidebarListPermille(layout.diffSidebarListPermille)));
        return out;
    }

    bo::SessionLayout SessionStateService::decodeLayout(const std::string_view text)
    {
        bo::SessionLayout layout;
        bo::WindowGeometry window;
        forEachEntry(text, [&layout, &window](const std::string_view key, const std::string_view value)
        {
            const auto number = parseInt(value);
            if (key == "window.maximized")
            {
                window.maximized = value == "true";
            }
            else if (key == "terminal.visible")
            {
                layout.terminalVisible = value == "true";
            }
            else if (key == "terminal.maximized")
            {
                layout.terminalMaximized = value == "true";
            }
            else if (!number)
            {
                return;
            }
            else if (key == "window.x") window.x = *number;
            else if (key == "window.y") window.y = *number;
            else if (key == "window.width") window.width = *number;
            else if (key == "window.height") window.height = *number;
            else if (key == "inspector.width") layout.inspectorWidth = bo::clampInspectorWidth(*number);
            else if (key == "terminal.height") layout.terminalHeight = bo::clampTerminalHeight(*number);
            else if (key == "diff_sidebar.width") layout.diffSidebarWidth = bo::clampDiffSidebarWidth(*number);
            else if (key == "diff_sidebar.list_permille")
                layout.diffSidebarListPermille = bo::clampDiffSidebarListPermille(*number);
        });

        // A partial or negative size is no size: the window keeps its default geometry (the maximized flag stays)
        if (!window.hasSize())
        {
            window = bo::WindowGeometry{.maximized = window.maximized};
        }
        layout.window = window;
        return layout;
    }

    std::expected<bo::LastSession, SessionStateError> SessionStateService::loadLastSession() const
    {
        const auto value = store_.get(keys::kLastSession);
        if (!value)
        {
            return std::unexpected(toError(value.error()));
        }
        return value->has_value() ? decodeLastSession(**value) : bo::LastSession{};
    }

    std::expected<void, SessionStateError> SessionStateService::saveLastSession(const bo::LastSession& session) const
    {
        if (const auto res = store_.set(keys::kLastSession, encode(session)); !res)
        {
            return std::unexpected(toError(res.error()));
        }
        return {};
    }

    std::expected<bo::SessionLayout, SessionStateError> SessionStateService::loadLayout() const
    {
        const auto value = store_.get(keys::kSessionLayout);
        if (!value)
        {
            return std::unexpected(toError(value.error()));
        }
        return value->has_value() ? decodeLayout(**value) : bo::SessionLayout{};
    }

    std::expected<void, SessionStateError> SessionStateService::saveLayout(const bo::SessionLayout& layout) const
    {
        if (const auto res = store_.set(keys::kSessionLayout, encode(layout)); !res)
        {
            return std::unexpected(toError(res.error()));
        }
        return {};
    }
} // namespace gf::session::bl
