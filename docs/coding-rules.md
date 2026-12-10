# Coding rules

Cross-cutting rules for the C++ code. Each one exists because breaking it caused a bug.

## Paths and text encoding

All text inside GitFlux is UTF-8 (`std::string`) or UTF-16 (`QString`). On Windows `std::filesystem::path`
converts to and from `std::string` through the ANSI code page: names outside it (accents on some systems, CJK,
Cyrillic, emoji) are corrupted, and some conversions throw `std::system_error`.

- Never use `path.string()`, `path.generic_string()`, `path(std::string)` or `path / std::string` for anything
  that is not plain ASCII. Use `core::pathToUtf8`, `core::genericPathToUtf8` and `core::utf8ToPath`
  (`src/core/shared/utf8_path.hpp`).
- Desktop code converts with `pathToQString` / `qStringToPath` (`src/desktop/services/qt_path.hpp`), never
  `QString::fromStdString(p.string())` or `std::filesystem::path(q.toStdString())`.
- Environment variables are read with `core::getEnvVar` (wide API on Windows, UTF-8 result).
- POSIX-only code may use `path.string()` / `path.c_str()`: there the native encoding is the byte string itself.
- Tests: `tests/unit/fs_watcher_unit_tests.cpp` ("non-ASCII names", "getEnvVar returns UTF-8 values"),
  `tests/unit/home_hub_viewmodel_unit_tests.cpp` ("keeps non-ASCII repository paths and names"),
  `tests/integration/diff_integration_tests.cpp` ("Non-ASCII file names...").

## `noexcept`

A function marked `noexcept` that lets an exception escape terminates the application. Path conversions,
allocations and `std::filesystem` calls without `std::error_code` can throw: either catch inside the function
(`FsEventClassifier::classify` falls back to "refresh") or do not mark it `noexcept`.

## Threads and lifetimes

- No detached threads: a thread that captures `this` is a member (`std::jthread`) stopped and joined by the
  destructor (e.g. the clone thread of `HomeHubViewModel`, which also kills the running `git clone`).
- A callback registered on an object that outlives the receiver is unregistered by the receiver's destructor.
  The setters wait for a call in flight (`NativePollingFsWatcher::setEventCallback`,
  `GitRepositoryWatcherService::setBatchCallback`): after they return the old callback never runs again.
- `AppBootstrap` tears down explicitly: event sources stopped, then the view models (which wait for their workers),
  then services, vault and stores.
- Git processes run in a job object: a cancel or a timeout ends git and the helpers it started
  (`git-remote-https`, ssh), not only `git.exe`.
- Tests: `tests/unit/fs_watcher_unit_tests.cpp` ("unregisters and waits for callbacks in flight"),
  `tests/unit/home_hub_viewmodel_unit_tests.cpp` ("A clone in progress is single and stopped...").

## Qt 6.4 QML compatibility (Ubuntu 24.04)

Ubuntu 24.04 ships Qt 6.4, which differs from Qt 6.6+/6.7+ in two QML areas:

- `import QtQuick.Controls.Basic` alone does not expose the attached `Overlay` and `SplitHandle` types on Qt 6.4
  (causing `ReferenceError: Overlay is not defined` / `SplitHandle is not defined`). Any QML file referencing
  `Overlay.` or `SplitHandle.` must include `import QtQuick.Controls` before `import QtQuick.Controls.Basic`.
  Guarded by `tests/unit/ui_utils_unit_tests.cpp`
  ("QML files using Overlay or SplitHandle import QtQuick.Controls for Qt 6.4 compatibility").
- Avoid `pragma ComponentBehavior: Bound` in QML files loaded via `Loader`, because Qt 6.4 rejects creating
  bound components inside a Loader's child context.

## Cross-platform CI test hygiene

- Canonicalize temporary paths returned by `std::filesystem::temp_directory_path()` with
  `std::filesystem::weakly_canonical` when asserting equality against `RepositoryService` paths: Windows runners
  expose 8.3 short paths (`RUNNER~1`) in `%TEMP%` while Git/OS APIs expand them to `runneradmin`, and macOS
  resolves `/var` to `/private/var`.
- Do not rely on QML test windows taller than ~640 px on Windows CI (`1024x768` virtual screen clamps tall
  windows), and wait for `QTest::qWaitForWindowExposed(&window)` before sending synthetic mouse events.
- Never destroy a `Loader`/`Repeater` delegate synchronously from inside its own `Keys.onPressed` or
  `onClicked` handler (defer with `Qt.callLater`), otherwise Qt 6.7's `QQuickDeliveryAgent` can hit a
  use-after-free SIGSEGV when finishing delivery of the input event.
