# Changelog

All notable changes to **Git Flux** are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [0.5.0] - 2027-01-01

### Added

- **History Cleanup with git-filter-repo**, the fifth official plugin (*Plugins → History Cleanup...*):
  - **Pick instead of typing:** every path the history ever had, including files deleted long ago that still take
    space, is listed with its size, as a searchable list or a tree; checking a folder covers its content. Authors and
    tags are picked from the history too. Laid out like Settings, one sidebar entry per kind of change.
  - **Filters and presets:** show only what is gone from HEAD, or files of some types, bigger than a size or changed
    by some authors, and select everything shown at once; folders tell how many of their files are gone. Presets
    select what is usually committed by mistake (Python caches, `bin/` and `obj/`, `node_modules/`, build output,
    system and editor files, logs, secrets...), and so does the repository's own `.gitignore`; rules that often hold
    real files are only applied when asked. Your own presets can be created, edited and duplicated from the built-in
    ones.
  - **Large files** can be checked one by one (removed with all their versions) or removed above a size wherever they
    are.
  - **Plan** with typed operations only: remove files or folders, keep only some of them, remove big files, replace
    text in files or in commit messages (secrets are always shown masked), fix author names and emails, move a file or
    folder, keep one folder as the new root, move everything into a folder, rename tags.
  - **Review** before anything changes: uncommitted changes, an operation in progress, bare, shallow or empty
    repositories block the rewrite; untracked files, worktrees, submodules and remotes are pointed out. The run button
    needs the repository name typed exactly.
  - **Safe by default:** a full backup (`git bundle`, verified) is taken before every rewrite; if git-filter-repo
    fails or the rewrite is cancelled, the repository is restored from it automatically. The repository stays locked
    during the rewrite, remotes and upstreams removed by git-filter-repo are put back, and past backups can be
    restored from the *Backups* page (folder and number kept in the plugin settings).
  - **Force push with lease** of the rewritten branches: a branch is pushed only if the remote still has the commit it
    had before the rewrite, so work pushed by others in the meantime is never overwritten.
  - **From the secret scan:** a Gitleaks finding can be removed from history, either the whole file or, with a scan
    without redaction, only the secret; a reminder to revoke and rotate the leaked credential follows the rewrite.
- **Script plugins:** official plugins can now be Python 3 scripts. Python is never bundled: GitFlux finds it in
  `PATH` (`py -3` on Windows) or uses the interpreter chosen in the plugin settings, and shows *Python missing*
  otherwise. The Linux packages recommend `python3` (Arch: optional dependency).
- **Code Statistics (Tokei):**
  - **Exclusions for each repository**, edited in a side panel of the window and kept in the app settings (the
    repository is never touched): add patterns, right-click a folder or a file to exclude it, or tick presets (build
    output, dependencies, minified and generated files, lockfiles). The global patterns of the plugin settings still
    apply to every repository. `.gitignore`, `.ignore` and `.tokeignore` can be ignored for one repository too.
  - **Folders and Files views** next to Languages: a folder tree with the lines of everything below each folder, and
    the biggest files first; clicking a language lists its files.
  - **Embedded code** (e.g. code blocks in Markdown) is counted under its own language, and can be left out without
    running Tokei again. A banner tells which exclusions apply and when a language is only approximate.
  - **Export** as Markdown, CSV or JSON, to the clipboard or to a file (the JSON file lists every file).
  - Reopening the window reuses the last report for a few minutes, until a file of the repository changes (changes
    inside `.git`, such as a fetch or a commit, do not count); a report the files moved past is marked as such.
    *Refresh* always runs Tokei.

- **Hunk and line-level staging, unstaging and discarding:** in working-tree diffs (Inline, Split, and Hunk views),
  each hunk header offers *Stage hunk* / *Discard hunk* (unstaged and untracked files) or *Unstage hunk* (staged
  files), and selecting or right-clicking changed lines offers *Stage*, *Unstage*, and *Discard* actions via a
  selection bar and the context menu. Destructive discards ask for confirmation, CRLF endings are preserved, and
  patches are streamed to `git apply` over `stdin` without temporary files.

- **Reset from a branch badge:** the branch menu of the history has a *Reset current branch here* submenu (Soft,
  Mixed, Hard) that moves the checked-out branch to the commit of the clicked branch or tag; Hard asks for
  confirmation. Like the commit menu, it can be renamed, reordered or hidden in *Settings → Context menus*. A branch
  menu already customized gets the new actions from the editor's *Add* list.

- **Layout presets by section:** a preset can now hold the panels, the diff preferences (mode, context lines,
  wrapping, Markdown and SVG previews, file history sidebar side) and the repository toolbar. Applying one shows
  which parts change, where (this workspace or the shared layout) and how the open diff will change, and only the
  chosen parts are applied. A workspace keeps only what it changed (the diff field by field), so it still follows
  *Settings → Commits* for the rest. *Save current layout* chooses which parts to keep.
  - **Repository toolbar** in *Settings → Context menus*: reorder or hide its buttons and choose which ones go on the
    right side.
  - The shared layout is written in one transaction: a failed write changes nothing. A workspace layout that could
    not be saved shows a warning next to the Layout button; clicking it tries again.
  - Layouts and presets from a newer version are kept as they are, and *Use the shared layout* is the only way to
    replace them.

- **Background auto-fetch** in Settings, off by default: fetches the active repository, the open tabs or every managed
  repository at a chosen interval (1 minute to 24 hours, 5 minutes by default). A repository that keeps failing is
  tried less often.

- **Custom avatar** in *Settings → Commits*: an image shown for the commits of the e-mail addresses you list (`*`
  matches any text), even with online avatars off.

- **Inline commit description** in *Settings → Commits*, off by default: shows the commit description next to its title
  in the commit list.

### Changed

- **Commit avatars** come from the server of the repository's remote (GitHub, GitLab, Gitea/Forgejo, Bitbucket) and
  from the accounts of your saved profiles, using the token saved for each server. The e-mail search on GitHub and the
  direct Gravatar lookup are gone.
  - **Online avatars are now on by default**; a choice already saved is kept. They can be turned off in
    *Settings → Commits*.

- **WinGet:** the package ID is now `Dokjolly0.GitFlux`. To move from `GitFlux.GitFlux` (0.4.0), uninstall it and
  install the new one.

- **Code Statistics:** Tokei now runs on `.` inside the repository, so exclusion patterns holding a `/` match from the
  repository root as in `.gitignore` (with an absolute path Tokei ignored them).

- **Commit graph:** hovering a branch badge opens the commit's references, as the "+N" chip does.

### Fixed

- **Commit graph:** a branch dropped on a commit with several branches no longer always goes to the first one: unless
  it lands right on a badge, a menu lists every branch of the commit (local ones first) before the drop actions.

## [0.4.0] - 2026-12-12

### Added

- **Linux packages with Qt included:** AppImage, `.deb`, `.rpm`, Arch `.pkg.tar.zst` and a portable `.tar.gz`, all built
  from one AppDir (`scripts/package/package_all_linux.sh`, or `package_linux_in_docker.sh` to build in Ubuntu 24.04 like
  the release). They no longer depend on the distribution's Qt and run on glibc 2.39+: Ubuntu 24.04+, Debian 13+,
  Fedora 40+, Arch Linux, openSUSE Tumbleweed. Native Wayland and X11.
  - The deb, rpm and Arch packages install into `/opt/git-flux` and use the system's OpenSSL 3; the AppImage and the
    tarball carry their own.
  - Every package is installed and started in clean Ubuntu 24.04/26.04, Debian 13, Fedora and Arch containers before
    a release is published.
  - The one-line installer covers openSUSE and falls back to the AppImage on other distributions.
- **Terminal command history per repository:**
  - Saved in SQLite and shared by every tab of the repository (each tab keeps its own Up/Down position); a command run
    again moves to the newest position instead of repeating.
  - Lines starting with a space are not saved; lines longer than 4 KiB or containing obvious credentials (URL
    passwords, GitHub/GitLab/AWS/Slack/`sk-` tokens, PEM private keys) stay in memory only.
  - **Ctrl+R** history search popup (customizable shortcut): filters as you type, Enter puts the command in the prompt
    without running it.
  - `Settings > Terminal`: save on/off, commands kept per repository (1,000 / 10,000 / 50,000 / unlimited / custom),
    clear all history; "Clear repository history" in the terminal tab menu.
- **Multi-line commands:** the prompt wraps and grows up to 8 lines. Enter runs, Shift+Enter adds a line, Enter also
  adds a line when the shell would wait for more input (trailing `\`, `` ` `` or `^`, open quotes, trailing operators,
  following the active shell), Ctrl+Enter always runs. The history and the output keep the line breaks.
- **Terminal preferences (`Settings > Terminal`):** open the terminal at startup (closed, as last time, open) or when
  opening a repository, default shell for new tabs, font size, built-in pager on/off and its line threshold, lines
  kept per tab, inline suggestions, smart Enter.
- **Secret scanner (Gitleaks):** choose scope, ignored files, maximum file size, history depth and timeout before
  starting; live progress with elapsed time and cancellation; inspect each finding (source excerpt, file and lines,
  rule, commit) with the redaction policy applied. Repository `.gitleaks.toml` rules are extended, not replaced.
- Plugins stream their output line by line and can set environment variables for the child process.

### Changed

- **Qt 6.12 LTS everywhere:** one Qt version, pinned in `.qt-version`, for local builds, CI and releases on Linux,
  Windows (MSVC 2022) and macOS. `scripts/linux/install_qt.sh` installs it locally; CMake refuses older versions.
- Branch, stash, conflict and plugin dialogs load only when opened, and memory is given back to the system after
  plugin operations.

### Removed

- Support for Ubuntu 22.04 and older distributions, and for building with Qt older than 6.12.

### Fixed

- Windows build (ambiguous `buildWindowsEnvironmentBlock`) and translations build on older Qt versions in CI.
- Terminal history on Windows: a long command no longer breaks it (MSVC regex complexity limit).
- Plugin JSON decimals (e.g. Gitleaks entropy) are parsed the same under every desktop locale.
- The same shell is no longer listed twice when `$SHELL` and `/bin` point to it.
- Italian translations are kept by `lupdate` and cover the new terminal settings.

## [0.3.0] - 2026-12-10

### Added

- **Official Plugins Subsystem (`Settings > Plugins`):**
  - Curated first-party plugin architecture (Zero-Qt Core ports/services + `NativeExternalProcessRunner` with Win32 Job Objects / POSIX `posix_spawn` + `PluginPrebuiltInstaller` with HTTPS host allowlist, manual redirect validation, SHA-256 verification, and anti-Zip-Slip extraction).
  - Binary resolution modes per plugin: **Managed prebuilt download**, **System `PATH`**, or **Custom executable path** (with architectural hooks prepared for future third-party plugins, currently disabled by policy).
  - **Tokei (`v12.1.2`) — Code Statistics (`Ctrl+Shift+L`):** language breakdown chart and sortable/filterable table (files, lines, code, comments, blanks) with Markdown summary export.
  - **Gitleaks (`v8.30.1`) — Secret Scanner (`Ctrl+Shift+K`):** scan working tree, staged changes, or Git history for hardcoded secrets, tokens, and API keys with optional redaction and Markdown export.
  - **git-cliff (`v2.14.2`) — Changelog Generator (`Ctrl+Shift+G`):** generate structured Markdown changelogs (Unreleased, Latest Tag, Full History) with chunked virtualized `ListView` preview/raw modes, clipboard copy, and safe in-repo `CHANGELOG.md` export.
  - **ripgrep (`16.0.0`) — Code Search (`Ctrl+Shift+F`):** fast full-text and regex search across the active repository or all open workspace tabs with match highlighting, glob filters, and location copy.
  - Redesigned `Settings > Plugins` page with distinct color-accented cards, collapsible configuration drawers, pinned search bar, Search button, and status filters (`All` / `Enabled` / `Installed`).
  - Unified **Plugins** toolbar menu in `WorkspaceSessionView` showing only enabled, ready plugins.
  - Cross-platform prebuilt assets across Windows (x64 & ARM64), Linux (x64 & ARM64), and macOS (x64 & ARM64).
- **Integrated Terminal Upgrades:**
  - Shell-aware command completion, `PATH` executable discovery, and inline ghost-text autosuggestions.
  - PTY no-echo password prompt detection with masked input in the prompt bar.
- **File & Line History (`git log -L`):**
  - Streamed line-range history (`Ctrl+Shift+H`) and file history (`Ctrl+H`) with resizable commit/files sidebar and block-restricted diffs.
  - Customizable diff defaults (view mode, context lines, word wrap, rich preview defaults, and max diff lines limit).
- **CI & Unified Packaging Version:**
  - Dedicated multi-platform CI workflow (`.github/workflows/ci.yml`) running Linux (Ubuntu 24.04 / Qt 6.4), Windows (MSVC x64 / Qt 6.7), and macOS (Clang / Homebrew Qt 6) builds, test suites, and startup smoke tests on `develop` and pull requests.
  - `dry_run` default and branch guards on `.github/workflows/release.yml` so manual runs cannot accidentally publish releases, WinGet PRs, or GitHub Pages.
  - Unified version resolution (`scripts/package/read_version.sh` and `package_windows.ps1`) reading directly from `CMakeLists.txt`, backed by automated packaging-version consistency tests.

### Performance

- **Virtualized `ChangelogModal` Rendering:** chunked Markdown splitting on the worker thread and `ListView` virtualization eliminate Qt Quick's per-`TextEdit` glyph-node limits on large (>100 KB / 1,800+ line) changelogs while reducing GPU memory and scroll latency.
- **Diff Viewer & Memory Reclamation:** C++ models for Split, Hunk, and Blame views, lazy pane loading, lightweight `StyledText` highlighting in NoWrap mode, shared QML theme singleton, diff viewer unloading on close, Qt Quick scene graph cache release, and Windows Segment Heap enablement.
- **Markdown Preview:** block-specific subtrees in rich Markdown diff/preview.

### Security & Stability

- Completed full security and concurrency audit remediation (`docs/audit-remediation.md`):
  - Single-call `symlink_status` and key protection in `CryptoVault`, NTFS junction and symlink boundary hardening, repo-confined file/discard operations, and Git option-injection refusal.
  - Safe `PATH` lookup restricted to absolute directories (CWE-427), direct process spawning without shell invocation, and credential environment isolation.
  - Strict UTF-8 path conversion on Windows, guarded shutdown teardown order across watcher/terminal/clone workers, and opt-in GitHub avatar lookup.
- Fixed multiple UI/UX issues across commit history graph, commit box drafts, branch/stash managers, modals, keyboard shortcuts, and `SessionTabBar` hover menu determinism on Windows.

### Localization (i18n)

- Completed full Italian translation catalog (`1,597` finished entries, `0` unfinished, `0` vanished).
- Routed all plugin Core catalog summaries, diagnostics, and installer/process errors through `CoreMessages` + `translateCoreMessage()`, with live EN↔IT retranslation in `AppBootstrap`.
- Replaced all remaining hardcoded Italian and untranslated English strings across QML views and added automated QML hardcoded-Italian regression guards.

## [0.2.0] - 2026-11-28

### Added

- Settings modal persisted in SQLite (`general.language`, clone defaults, Home column visibility, multi-commit selection scope, theme selection, and customizable keyboard shortcuts).
- Runtime English / Italian localization (`LanguageManager` + `git_flux_it.ts`) with system locale detection on first run.
- Multi-platform distribution packaging (`.deb`, `.rpm`, `.pkg.tar.zst`, `.tar.gz`, Windows `.zip` / Inno Setup `.exe`, macOS `.dmg` / `.zip`, APT repository on GitHub Pages, and WinGet manifests).
- Git Profiles & encrypted `CryptoVault` credential storage with HTTPS/SSH diagnostics.

## [0.1.0] - 2026-11-07

### Added

- Initial public release of Git Flux (Phases 1–5): Zero-Qt C++23 Clean Architecture Core, native `posix_spawn` / Win32 Job Objects Git executor, SQLite catalog (Repositories, Groups, Workspaces), Quick Open, multi-tab sessions, Working Tree / Staging / Diff Viewer, Branch & Stash Managers, Commit History Graph, Interactive Rebase & 3-Way Conflict Resolver, debounced File System Watcher, and Multi-Repository Batch Coordinator.
