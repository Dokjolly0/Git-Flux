# Plugins Architecture

GitFlux includes a modular plugin system designed around **Clean Architecture** (Zero-Qt C++23 Core) with a curated, official-first security model.

## Scope (v1) and Future Third-Party Extensibility

In v1, GitFlux enables **only officially supported plugins** distributed as pinned precompiled binaries (verified with SHA-256) or resolved from the user's system `PATH` / custom executable path. Third-party / community plugins and local source compilation are intentionally disabled in v1, while the Core interfaces already provide clean extension points:

- **`PluginOrigin` (`Official` / `ThirdParty`):** `PluginManagerService` enforces an `Official`-only policy gate and rejects `PluginOrigin::ThirdParty` descriptors with `PluginErrorCode::ThirdPartyPluginsDisabled`.
- **`IPluginCatalogProvider`:** currently implemented by `OfficialPluginCatalog` (compiled-in metadata and SHA-256 checksums). Future releases can introduce a `CompositePluginCatalogProvider` combining local/remote manifest sources without changing domain services.
- **`IPluginInstaller`:** currently designed for prebuilt binary acquisition (`PluginPrebuiltInstaller`). Future installers (e.g., source-build or WASM) can plug into the same port.
- **Capability ports (`PluginCapability`, `ICodeStatsProvider`):** application services and UI depend on abstract capabilities rather than concrete tools, allowing additional providers (e.g., `scc`, `cloc`, `difftastic`, `gitleaks`) to be added cleanly.

## Layers

| Layer | Path | Namespace | Qt |
|---|---|---|---|
| Core Domain & Services | `src/core/modules/plugins/{bo,ports,bl}` | `gf::plugins` | No |
| Infrastructure (Process) | `src/infrastructure/process/` | `gf::infra::process` | No |
| Desktop Installer & ViewModels | `src/desktop/{services,viewmodels,ui/qml/views}` | `gf::desktop` | Yes |

## Official Plugins

### 1. Tokei (`tokei`) — Code Statistics

- **Capability:** `PluginCapability::CodeStats` (`ICodeStatsProvider` implemented by `TokeiCodeStatsAdapter`).
- **Upstream:** `https://github.com/XAMPPRocky/tokei` (`v12.1.2`, MIT / Apache-2.0).
- **Prebuilt targets:** Windows x64 (`RawExecutable`), Linux x64 (`.tar.gz`), Linux arm64 (`.tar.gz`), macOS x64 (`.tar.gz`), each pinned by exact SHA-256 digest and byte size.
- **Platforms without an upstream prebuilt asset** (e.g., macOS Apple Silicon `macos-arm64` and `windows-arm64` in v12.1.2) default automatically to `SystemPath` (`PATH` discovery, e.g., `brew install tokei`) or `CustomPath`.
- **Execution:** `tokei --output json [--hidden] [--no-ignore | --no-ignore-vcs] [--exclude <pattern>...] -- .` run directly without a shell, with the repository as working directory: patterns holding a `/` then match from the repository root like `.gitignore` patterns (`/docs/` is the top `docs` folder only, `build/` every folder named `build`), which Tokei does not do for an absolute input path. The global patterns (`exclude_patterns`) come first, then the repository's (`repository_settings`), without duplicates.
- **Output:** parsed by the zero-dependency C++23 `TokeiJsonParser`: languages, every file (`reports`, at most `TokeiJsonParser::kMaxFileEntries`, paths relative to the repository) and the code embedded in files of another language (`children`, `blobs`). Embedded code is added to its own language by default (`TokeiJsonParser::applyEmbedded`), like Tokei's summary.

### 2. Gitleaks (`gitleaks`) — Secret & Credential Scanner

- **Capability:** `PluginCapability::SecretScanner` (`ISecretScannerProvider` implemented by `GitleaksSecretScannerAdapter`).
- **Upstream:** `https://github.com/gitleaks/gitleaks` (`v8.30.1`, MIT).
- **Prebuilt targets:** Windows x64/arm64 (`.zip`), Linux x64/arm64 (`.tar.gz`), macOS x64/arm64 (`.tar.gz`), all pinned by exact SHA-256 digest.
- **Execution:** `gitleaks <dir | git --staged | git> --no-banner --exit-code 0 [--redact] --report-format json --report-path <tempFile> -- <repositoryPath>`. The temporary JSON report file is deleted immediately via an RAII guard after parsing, and raw secrets are masked by default (`--redact` + `GitleaksJsonParser::maskSecret`).

### 3. git-cliff (`git-cliff`) — Changelog Generator

- **Capability:** `PluginCapability::ChangelogGenerator` (`IChangelogGeneratorProvider` implemented by `GitCliffAdapter`).
- **Upstream:** `https://github.com/orhun/git-cliff` (`v2.14.2`, MIT / Apache-2.0).
- **Prebuilt targets:** Windows x64/arm64 (`.zip`), Linux x64/arm64 (`.tar.gz`), macOS x64/arm64 (`.tar.gz`), all pinned by exact SHA-256 digest.
- **Execution:** `git-cliff --repository <repositoryPath> [--unreleased | --latest] [--tag <tag>] [--strip header]`. Supports copying the generated Markdown or writing `CHANGELOG.md` safely inside the repository via `core::resolvePathInsideRepo(..., RepoSymlinkPolicy::RejectAll)`.

### 4. ripgrep (`ripgrep` / `rg`) — Fast Repository & Workspace Search

- **Capability:** `PluginCapability::CodeSearch` (`ICodeSearchProvider` implemented by `RipgrepCodeSearchAdapter`).
- **Upstream:** `https://github.com/BurntSushi/ripgrep` (`16.0.0`, MIT / Unlicense).
- **Prebuilt targets:** Windows x64/arm64 (`.zip`), Linux x64/arm64 (`.tar.gz`), macOS x64/arm64 (`.tar.gz`), all pinned by exact SHA-256 digest.
- **Execution:** `rg --json [--case-sensitive|--ignore-case] [--fixed-strings] [--word-regexp] [--hidden] --glob !.git/** [--glob <glob>...] -- <query> <repositoryPath>`. Supports searching both the active repository and all open workspace tabs (`CodeSearchService::searchRepositories`).

### 5. git-filter-repo (`git-filter-repo`) — History Analysis & Cleanup

- **Capability:** `PluginCapability::HistoryRewriter` (`IHistoryRewriterProvider` implemented by `GitFilterRepoAdapter`), driven by `HistoryRewriteService`.
- **Upstream:** `https://github.com/newren/git-filter-repo` (`v2.47.0`, MIT). A single Python 3 script, so the plugin is `PluginRuntime::Python3` with `minRuntimeVersion` 3.6.
- **Asset:** one `PlatformTarget::Any` `RawExecutable`, downloaded from `raw.githubusercontent.com` (in the installer allowlist) and pinned by SHA-256 and byte size.
- **Python is never bundled:** `PythonRuntimeResolver` (`IScriptRuntimeResolver`) looks for `py -3` / `python` / `python3` on Windows and `python3` / `python` elsewhere, or uses the interpreter chosen in the plugin options (`interpreter_path`). Without a suitable Python the plugin shows **Python missing** (`PluginInstallStatus::MissingRuntime`). `PluginManagerService::launchSpecFor()` returns the interpreter plus the script as `PluginLaunchSpec`.
- **Child environment:** `LANGUAGE=C` (untranslated, parsable output), `PYTHONUTF8=1`, `PYTHONIOENCODING=utf-8`, `PYTHONDONTWRITEBYTECODE=1`, `GIT_TERMINAL_PROMPT=0`, and the directory of GitFlux's git first in `PATH`. stdin is closed: filter-repo's stale `.git/filter-repo/already_ran` marker (which would ask a question) is deleted before every run, and `--sensitive-data-removal` (which prompts) is never used.
- **History inventory (read-only, plain git):** `HistoryInventoryReader` (`HistoryRewriteService::inventory()`) lists every path of every commit of every ref and the authors who changed it (one `git log --all --name-only -z` pass, which also gives the author and committer identities), the size of its versions (`git cat-file --batch-all-objects --batch-check` with `%(objectsize:disk)`, attributed through `git rev-list --objects --all`), whether HEAD still has it and the `.gitignore` files of HEAD (`git ls-tree -r -z HEAD`, then `git cat-file blob`; at most 200, 256 KiB each), the folders above them and the tags. Outputs are parsed while git writes them; at most 500,000 paths. The pickers of the modal use it: it needs neither the plugin nor Python.
- **Analysis (read-only, Core only):** `git filter-repo --analyze --report-dir <temp>`; `FilterRepoAnalysisParser` reads the report (sizes by path, deleted path, directory, extension and blob; 500 rows per list, 64 MiB per file) and the temp folder is removed by RAII. The modal uses the inventory instead.
- **Cleanup presets and filters (Core only):** `GitignoreMatcher` applies `.gitignore` rules as git does (negation, folder-only and anchored rules, `*`, `?`, `[...]`, `**`; the last match decides). `builtInCleanupPresets()` ships presets for Python, .NET, Node.js, Java/Kotlin, C/C++/CMake, Rust, Go, Unity, system files, editors, logs and secrets (from github/gitignore, CC0), each rule marked safe or *to review* (`bin/`, `build/`...). The user's presets are stored as JSON in the plugin option `cleanup_presets` (`HistoryRewriteService::cleanupPresets()` / `setUserCleanupPresets()`). `fileTypeOf()` sorts paths into the categories of the type filter.
- **Rewrite plans are typed:** `RewritePlan` holds `RewriteOperation`s — `RemovePaths`, `KeepOnlyPaths`, `StripBlobsBiggerThan`, `ReplaceText`, `RenamePath`, `RewriteIdentities`, `ReplaceMessageText`, `ExtractSubdirectory`, `MoveToSubdirectory`, `RenameTags`. `HistoryRewritePlanBuilder` validates them (relative paths without `..`, `.git`, line breaks or `==>`; one path selection per plan; mailmap and ref-name syntax) and builds `--force` plus one option group per operation. Paths, texts and identities go through files with an explicit `literal:` / `glob:` prefix per line; option values use the `--option=value` form. The `--*-callback` options (arbitrary Python) cannot be expressed.
- **Safety net (`HistoryRewriteSafety`, plain git):**
  - *Preflight* blocks bare, shallow, empty or dirty repositories, a rebase/merge/cherry-pick/revert/bisect in progress, and git older than 2.24; it warns about untracked files, linked worktrees, submodules, remotes and a detached HEAD.
  - *Backup*: `git bundle create --all`, verified with `git bundle verify`, plus `manifest.json` (HEAD, every ref, `remote.*` configuration, upstreams, plan summary without secrets) under `<backups>/<repo>-<hash>/<UTC timestamp>-<id>/`. A failed backup leaves nothing behind and stops the rewrite.
  - *Rewrite*: under `RepositoryLockCoordinator` from preflight to the end. The argument files live in an owner-only temp folder; files holding secrets are zeroed before removal.
  - *Automatic rollback*: if filter-repo fails or is cancelled, every ref is fetched back from the bundle (`+refs/*:refs/*` with `--prune`), then HEAD, the work tree, remotes and upstreams are restored. The restore itself is never cancelled; if it fails, the error names the bundle.
  - *After a successful rewrite*: the remotes and branch upstreams filter-repo removed are added back and backups beyond `keep_backups` are pruned. `commit-map` and `ref-map` give the counts shown to the user.
- **Force push:** `HistoryRewriteService::forcePush()` pushes the chosen branches with `--force-with-lease=refs/heads/<b>:<value of refs/remotes/<remote>/<b> before the rewrite>` (empty = must not exist yet), never a plain `--force`; HTTPS credentials come from the Git profiles.
- **Secret scan hand-off:** a Gitleaks finding can be sent to the plan ("Remove File from History..." or, for a scan without redaction and a single-line secret, "Replace Secret in History..."). The raw secret goes from `SecretScanViewModel` to `HistoryRewriteViewModel` through a C++ handler and is never exposed to QML nor shown unmasked.

## Persistence

Plugin configuration is stored in the existing `app_settings` SQLite table via `ISettingsStore` (`PluginSettingsCodec`) under the `plugins.<pluginId>.*` namespace (no schema migration required):

| Key | Description | Default |
|---|---|---|
| `plugins.<id>.enabled` | `true` / `false` | `false` |
| `plugins.<id>.binary_mode` | `managed` / `system` / `custom` | `managed` if prebuilt exists for platform, else `system` |
| `plugins.<id>.custom_path` | Absolute UTF-8 path to custom executable | empty |
| `plugins.<id>.managed_version` | Version installed under GitFlux's managed plugins dir | empty |
| `plugins.<id>.managed_path` | Absolute UTF-8 path to managed executable | empty |
| `plugins.tokei.opt.exclude_patterns` | Comma/semicolon/newline-separated exclusion patterns | empty |
| `plugins.tokei.opt.include_hidden` | `true` / `false` (`--hidden`) | `false` |
| `plugins.tokei.opt.sort_by` | `code` / `lines` / `files` / `name` | `code` |
| `plugins.tokei.opt.repository_settings` | Settings of each repository (JSON: `{"<normalized path>": {"exclude": [...], "ignoreFiles": bool, "vcsIgnore": bool}}`, defaults left out) | empty |
| `plugins.<id>.opt.interpreter_path` | Absolute path of the interpreter of a script plugin (empty = PATH lookup) | empty |
| `plugins.git-filter-repo.opt.backup_dir` | Absolute folder for rewrite backups (empty = `<app data>/backups/history-rewrite`) | empty |
| `plugins.git-filter-repo.opt.keep_backups` | Backups kept per repository after a rewrite (`0` = all, at most `100`) | `5` |
| `plugins.git-filter-repo.opt.cleanup_presets` | The user's History Cleanup presets (JSON: `id`, `name`, `fileTypes`, ordered `rules` of `{pattern, review}`) | empty |

## Desktop UI & Shortcuts

- **Settings → Plugins (`SettingsPluginsPage.qml`, `SettingsModal.qml`):**
  - Pinned search bar with dedicated **Search** button, status filter (*All* / *Enabled* / *Installed*), and **Refresh** button above a scrollable list of plugin cards.
  - Each official plugin (**Tokei**, **Gitleaks**, **git-cliff**, **ripgrep**, **git-filter-repo**) is rendered as a visually distinct card with a color-coded left accent stripe, elevated header band with dedicated icon badge, capability pill, version chip, live status badge, and enable/disable toggle.
  - Supports one-click **Install / Reinstall / Uninstall** with live download progress and **Cancel**, plus a collapsible **Configure** drawer containing the executable source selector (*Managed* / *System PATH* / *Custom* with `FileDialog`) and per-plugin persisted options.
- **Workspace Session Toolbar (`WorkspaceSessionView.qml`):**
  - A unified **Plugins** dropdown button appears whenever at least one official plugin is enabled and ready, listing each active tool with its keyboard shortcut plus a direct link to *Plugin Settings...*.
- **Plugin Modals & Default Shortcuts:**
  - **Code Statistics (`CodeStatsModal.qml`, `repo.codeStats` — `Ctrl+Shift+L`):** KPI cards, banner of the exclusions in use (and approximate languages, partial file list, cached result), proportional language bar, *Languages* / *Folders* / *Files* views (`CodeStatsPathListModel`: folder tree with totals, biggest files first, files of one language) with filter and sort, right-click *Exclude this folder/file*, an *Exclusions* side panel (repository patterns as chips, presets, global patterns read-only, ignore files, embedded code) and *Export* (Markdown, CSV, JSON to the clipboard or a file). A change to the exclusions is saved at once and runs Tokei again after 400 ms; the last four reports are reused for five minutes when the window opens again, *Refresh* always runs Tokei. The repository watcher drops the reports of a repository when a file of its working tree changes (`WorkspaceSessionViewModel::repositoryFilesChanged` → `CodeStatsViewModel::onRepositoryFilesChanged`; paths with a `.git` component, submodules included, do not count) and the banner marks the report shown as outdated; a report whose files changed while Tokei ran is shown as outdated and never cached.
  - **Secret Scanner (`SecretScanModal.qml`, `repo.secretScan` — `Ctrl+Shift+K`):** Staged / Working Tree / Git History scope switcher, `--redact` toggle, rule/file filter, findings table with masked previews, *Copy Markdown*.
  - **Changelog Generator (`ChangelogModal.qml`, `repo.changelog` — `Ctrl+Shift+G`):** Unreleased / Latest Tag / Full History scope, optional release `--tag`, rendered Markdown preview & raw toggle, *Copy Markdown*, safe *Save CHANGELOG.md*.
  - **Code Search (`CodeSearchModal.qml`, `repo.codeSearch` — `Ctrl+Shift+F`):** Active Repo or All Open Tabs multi-repo search, Case/Regex/Word toggles, glob filter, highlighted match snippets, and `file:line:column` copy.
  - **History Cleanup (`HistoryRewriteModal.qml`, *Plugins → History Cleanup...*):** laid out like Settings, with a sidebar entry per kind of change and a count badge (*Files and Folders* counts files: a folder its whole content, a pattern once); each editor changes the plan directly. *Files and Folders* picks from every path of the history (`HistoryPathListModel`: flat list or tree, search, name/size sort, folders cover their content, deleted files marked; a click on a partly selected folder clears it, a folder whose whole content is picked becomes the folder, a double click opens a folder in the tree without changing the selection, and the summary says how many selected files the filters hide; filters by status — all, in HEAD, only in the history —, file type, minimum size and author, together with the search, with *Select Shown* / *Unselect Shown*; in the tree a folder tells how many of its files are gone from HEAD, or how many match the filters; remove or keep only the selection; name patterns under *Patterns...*; *Presets...* lists the repository's `.gitignore`, the built-in and the user's presets with what they match, shows a preset's matches as a filter, adds them to the selection — rules to review only when asked — and creates, edits, duplicates or deletes the user's presets). *Large Files* lists the files with a version bigger than a size: a checked file joins the selection of *Files and Folders* (removed with every version), and a separate checkbox removes every version bigger than the size wherever it is. *Secrets in Files* and *Commit Messages* keep a masked add/remove list. *Authors* picks an identity of the history, *Folder Structure* a file or folder to move or to make the new root, *Tags* previews the rename on the actual tags. Then *Review* (changes, preflight checks, backup folder; the run button needs the repository name typed exactly), *Done* (summary, credential-rotation reminder, lease-protected force push) and *Backups* (list, copy path, restore with typed confirmation). No shortcut on purpose.

## Testing

- **Core unit tests (Zero-Qt):** `tests/unit/plugins_core_unit_tests.cpp` covers `OfficialPluginCatalog`, `PluginOrigin::ThirdParty` policy rejection, binary resolution (`Managed`, `SystemPath`, `CustomPath` with non-ASCII UTF-8 paths), `PluginSettingsCodec`, `TokeiJsonParser` (UTF-8, surrogate pairs, `"Total"` deduplication, depth limit, malformed JSON, files and relative paths, embedded code, file cap), `TokeiCodeStatsAdapter` arguments (`--`, merged exclusions, ignore flags), the repository settings codec, and `CodeStatsService` (repository settings, Markdown / CSV / JSON export).
- **Infrastructure integration tests:** `tests/integration/plugins_infra_integration_tests.cpp` covers `NativeExternalProcessRunner` (real process execution, stderr/non-zero exit capture, `maxOutputBytes` cap, cooperative `std::stop_token` cancellation, and CWE-427 safe `PATH` lookup) and, with `tokei` in `PATH` or `GF_TEST_TOKEI=<path>`, the real Tokei with repository-anchored exclusions (skipped otherwise).
- **History rewriting:** `tests/unit/history_cleanup_core_unit_tests.cpp` (`.gitignore` matching, file types, built-in presets, preset storage format), `tests/unit/history_rewrite_core_unit_tests.cpp` (catalog entry, user presets in the plugin option, report parser, adapter arguments/environment, plan validation and building, manifests, push porcelain parsing), `tests/unit/plugins_script_runtime_unit_tests.cpp` (Python resolver, `Any` assets, launch specs), `tests/unit/history_rewrite_viewmodel_unit_tests.cpp` (path model: list, tree, search, filters, folder totals, folder selection, partly selected folders, revert of a toggle, files hidden by the filters, bulk selection, shared selection, preset matches; presets on a real repository; inventory and pickers on a real repository; plan editing; the whole flow on a real repository with a fake provider), `tests/unit/settings_qml_unit_tests.cpp` (the modal reads the inventory, a click on a path fills the plan, the badge counts files, a double click in the tree keeps the selection, filters and *Select Shown*, presets from the popup, large files checked into the selection and the size limit, Review runs the checks) and `tests/integration/history_rewrite_integration_tests.cpp` (inventory, preflight, backup/restore, rollback on failure and cancellation, lease-protected push; with `GF_TEST_GIT_FILTER_REPO=<path to the script>` or the script in `PATH`, analysis and rewrites with the real git-filter-repo, skipped otherwise).
- **Desktop installer, ViewModel & QML tests:** `tests/unit/plugins_viewmodel_unit_tests.cpp` covers `PluginPrebuiltInstaller` (HTTPS allowlist, Zip-Slip member validation, SHA-256 match/mismatch, atomic install/uninstall, ThirdParty rejection), `PluginsViewModel` (including Core message localization via `CoreMessages`), `CodeStatsViewModel` (folder and file views, exclusions saved and debounced, presets, cache and its invalidation by working tree changes, exports), `SecretScanViewModel`, `ChangelogViewModel` (including path-traversal refusal on `saveToRepository` and `chunkMarkdown()` splitting of large >100 KB changelogs for virtualized `ListView` rendering in `ChangelogModal.qml` to avoid Qt Quick's per-`TextEdit` glyph-node limits), and `CodeSearchViewModel` (multi-repo search and highlight slicing); `tests/unit/settings_qml_unit_tests.cpp` verifies `SettingsModal.openArea("plugins")`, `SettingsPluginsPage.qml`, runtime language refresh, plugin modals loading, and `CodeStatsModal.qml` (view switch, exclusions panel adding a pattern).

## Localization (i18n)

- Core plugin catalog summaries (`OfficialPluginCatalog`) and diagnostics/errors emitted by `PluginManagerService`, the capability services/adapters, `NativeExternalProcessRunner`, and `PluginPrebuiltInstaller` remain English UTF-8 in Core/Infrastructure and are listed in `src/desktop/i18n/core_message_catalog.cpp` (`CoreMessages` context).
- `PluginsViewModel`, `CodeStatsViewModel`, `SecretScanViewModel`, `ChangelogViewModel`, `CodeSearchViewModel` and `HistoryRewriteViewModel` translate Core summaries and errors through `translateCoreMessage()`.
- `AppBootstrap::registerWithQml()` refreshes `PluginsViewModel` immediately after installing the initial `QTranslator` and re-triggers `PluginsViewModel::refresh()` + `CodeStatsViewModel::retranslate()` whenever `SettingsViewModel::languageChanged` fires, so switching between English and Italian updates cached plugin summaries, diagnostics, and chart labels without restarting.
