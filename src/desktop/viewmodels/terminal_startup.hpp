#pragma once

#include "core/modules/settings/bo/terminal_settings.hpp"

namespace gf::desktop
{
    class TerminalSessionViewModel;
    class SessionLayoutViewModel;

    /// Shows the terminal dock at startup as `mode` says: closed, open, or as saved in `layout` at the last
    /// exit (open or closed, maximized or not). Then keeps `layout` following the dock, so the next startup
    /// can restore it; the connections end with either view model.
    void setUpTerminalStartup(TerminalSessionViewModel& terminal,
                              SessionLayoutViewModel& layout,
                              gf::settings::bo::TerminalStartupMode mode);
} // namespace gf::desktop
