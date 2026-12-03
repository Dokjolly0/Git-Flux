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

## Arguments passed to git

Branch, tag and remote names, URLs and revisions reach git as command-line arguments. A value starting with `-`
would be parsed as an option: `--upload-pack=<cmd>` as a URL or remote runs a command, `--output=<file>` as a
revision makes `git diff`/`git show` write a file.

- Every `NativeRepositoryGitOps` operation that receives such a value calls `detail::rejectOptionLike(...)`
  (`src/infrastructure/git/native/native_git_ops_internal.hpp`) before running git and fails with
  `InvalidOperation`. The only option accepted as a value is `--all` as a `git log` range.
- `clone`, `fetch`, `pull`, `push` and `merge` also put `--` before their positional arguments.
- File paths always follow `--` (they may legitimately start with `-`).
- Validation in the services matches git's rules: `isValidRefName` follows `git check-ref-format` (no
  component starting with `.` or ending in `.lock`, no leading `-`), `isValidRemoteName` refuses a leading `-`.
- Tests: `tests/integration/remote_merge_integration_tests.cpp` ("Git operations refuse values that git would read
  as options") and `tests/unit/core_git_unit_tests.cpp` ("Ref and remote names follow git check-ref-format").

## File paths from the UI and from git output

- Every direct file access with a repository-relative path (discard fallback, conflict file read and write,
  working-tree blob read, untracked diff with `--no-index`) goes through `detail::resolveInsideRepo`: absolute
  or rooted paths and `..` components are refused, and the resolved path (`weakly_canonical`, so symlinked
  folders are followed) must stay under the repository.
- The services validate the same paths first (`validateRelativeFilePath`), including `GitConflictService`.
- `discardFiles` uses literal pathspecs (a file named `*.txt` is not a pattern). When `git restore` fails on a
  tracked file (for example because of `index.lock`) the error is returned: `git clean` and the direct removal are
  used only for untracked content, and a removal counts as done only when the path is really gone.
- Tests: `tests/integration/staging_integration_tests.cpp` ("Discard and conflict writes never fake success nor
  leave the repository").
