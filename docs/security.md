# Security rules

GitFlux works on repositories that may come from anyone: file names, file contents, branch and remote names
and URLs from provider APIs are untrusted input. These rules keep that input from running code or touching
files outside the repository. Each rule names the code that enforces it and its test.

## Opening files with the system application

"Open" / "Before" / "After" in the rich preview hand a file to the shell (`QDesktopServices::openUrl`,
`ShellExecute` on Windows). For an executable or a script that means running it.

- Only passive document formats are opened: images, PDF, text and Markdown, modern Office and OpenDocument files
  (no macro-enabled or legacy formats), audio, video, fonts and browsable archives
  (`src/desktop/services/external_open_policy.hpp`, an allowlist). Everything else, including unknown
  extensions, `.exe`, `.bat`, `.ps1`, `.vbs`, `.js`, `.lnk`, `.jar`, `.html`, `.docm`, is refused.
- `DiffViewModel.canOpenExternally` hides the buttons for refused files; `openPreviewExternally` checks again.
- Older revisions are extracted to `%TEMP%/git-flux-preview/<random>/`, created exclusively; folders older than a
  day are removed the first time a preview is extracted.
- Test: `tests/unit/diff_preview_unit_tests.cpp` ("Only passive document formats...").

## Finding the git executable

- `GitDiscovery::findInPath` walks `PATH` itself and accepts only absolute directories and regular files. It
  replaced `SearchPathW(nullptr, ...)`, which looks in the current directory first: with a repository as the
  current directory, a `git.exe` committed into it would have been run (CWE-427). Relative and empty `PATH`
  entries, which also resolve against the current directory, are skipped; a directory named `git` is not taken
  for the executable on POSIX.
- Test: `tests/unit/core_git_unit_tests.cpp` ("GitDiscovery searches only absolute PATH entries...").
