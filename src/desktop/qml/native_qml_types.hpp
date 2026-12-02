#pragma once

namespace gf::desktop
{
    /// Registers the C++ helpers used by the QML views as singletons of the `GitFlux.Native` module
    /// (`import GitFlux.Native`): FluxIcons (icon catalog), FluxShortcuts (keyboard shortcut catalog), UiUtils
    /// (path / file-list helpers) and SmoothScrollRegistry (shared state of SmoothWheelScroller). One instance of
    /// each per QML engine.
    ///
    /// Registration is process-wide and idempotent: the app calls it from AppBootstrap::registerWithQml, tests
    /// from ensureQtApp() and benchmarks from main(). A view importing GitFlux.Native fails to compile if it was
    /// not called, so a missing registration cannot go unnoticed.
    void registerNativeQmlTypes();
} // namespace gf::desktop
