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
