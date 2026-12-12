#include "desktop/viewmodels/terminal_startup.hpp"

#include "desktop/viewmodels/session_layout_viewmodel.hpp"
#include "desktop/viewmodels/terminal_session_viewmodel.hpp"

namespace gf::desktop
{
    void setUpTerminalStartup(TerminalSessionViewModel& terminal,
                              SessionLayoutViewModel& layout,
                              const gf::settings::bo::TerminalStartupMode mode)
    {
        using gf::settings::bo::TerminalStartupMode;
        switch (mode)
        {
        case TerminalStartupMode::Hidden:
            break;
        case TerminalStartupMode::Open:
            terminal.setIsVisible(true);
            break;
        case TerminalStartupMode::Restore:
            terminal.setIsMaximized(layout.terminalMaximized());
            terminal.setIsVisible(layout.terminalVisible());
            break;
        }

        const auto record = [&terminal, &layout]
        {
            layout.setTerminalState(terminal.isVisible(), terminal.isMaximized());
        };
        record();
        QObject::connect(&terminal, &TerminalSessionViewModel::visibilityChanged, &layout, record);
        QObject::connect(&terminal, &TerminalSessionViewModel::maximizedChanged, &layout, record);
    }
} // namespace gf::desktop
