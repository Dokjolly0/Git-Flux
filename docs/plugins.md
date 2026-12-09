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
- **Execution:** `tokei --output json [--hidden] [--exclude <pattern>...] -- <repositoryPath>` run directly without a shell; output is parsed by the zero-dependency streaming C++23 `TokeiJsonParser`.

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

## Desktop UI & Shortcuts

- **Settings → Plugins (`SettingsPluginsPage.qml`, `SettingsModal.qml`):**
  - Pinned search bar with dedicated **Search** button, status filter (*All* / *Enabled* / *Installed*), and **Refresh** button above a scrollable list of plugin cards.
  - Each official plugin (**Tokei**, **Gitleaks**, **git-cliff**, **ripgrep**) is rendered as a visually distinct card with a color-coded left accent stripe, elevated header band with dedicated icon badge, capability pill, version chip, live status badge, and enable/disable toggle.
  - Supports one-click **Install / Reinstall / Uninstall** with live download progress and **Cancel**, plus a collapsible **Configure** drawer containing the executable source selector (*Managed* / *System PATH* / *Custom* with `FileDialog`) and per-plugin persisted options.
- **Workspace Session Toolbar (`WorkspaceSessionView.qml`):**
  - A unified **Plugins** dropdown button appears whenever at least one official plugin is enabled and ready, listing each active tool with its keyboard shortcut plus a direct link to *Plugin Settings...*.
- **Plugin Modals & Default Shortcuts:**
  - **Code Statistics (`CodeStatsModal.qml`, `repo.codeStats` — `Ctrl+Shift+L`):** KPI cards, proportional language bar, filter/sort table, *Copy Markdown*.
  - **Secret Scanner (`SecretScanModal.qml`, `repo.secretScan` — `Ctrl+Shift+K`):** Staged / Working Tree / Git History scope switcher, `--redact` toggle, rule/file filter, findings table with masked previews, *Copy Markdown*.
  - **Changelog Generator (`ChangelogModal.qml`, `repo.changelog` — `Ctrl+Shift+G`):** Unreleased / Latest Tag / Full History scope, optional release `--tag`, rendered Markdown preview & raw toggle, *Copy Markdown*, safe *Save CHANGELOG.md*.
  - **Code Search (`CodeSearchModal.qml`, `repo.codeSearch` — `Ctrl+Shift+F`):** Active Repo or All Open Tabs multi-repo search, Case/Regex/Word toggles, glob filter, highlighted match snippets, and `file:line:column` copy.

## Testing

- **Core unit tests (Zero-Qt):** `tests/unit/plugins_core_unit_tests.cpp` covers `OfficialPluginCatalog`, `PluginOrigin::ThirdParty` policy rejection, binary resolution (`Managed`, `SystemPath`, `CustomPath` with non-ASCII UTF-8 paths), `PluginSettingsCodec`, `TokeiJsonParser` (UTF-8, surrogate pairs, `"Total"` deduplication, depth limit, malformed JSON), `TokeiCodeStatsAdapter` argument safety (`--`), and `CodeStatsService` Markdown formatting.
- **Infrastructure integration tests:** `tests/integration/plugins_infra_integration_tests.cpp` covers `NativeExternalProcessRunner` (real process execution, stderr/non-zero exit capture, `maxOutputBytes` cap, cooperative `std::stop_token` cancellation, and CWE-427 safe `PATH` lookup).
- **Desktop installer, ViewModel & QML tests:** `tests/unit/plugins_viewmodel_unit_tests.cpp` covers `PluginPrebuiltInstaller` (HTTPS allowlist, Zip-Slip member validation, SHA-256 match/mismatch, atomic install/uninstall, ThirdParty rejection), `PluginsViewModel` (including Core message localization via `CoreMessages`), `CodeStatsViewModel`, `SecretScanViewModel`, `ChangelogViewModel` (including path-traversal refusal on `saveToRepository` and `chunkMarkdown()` splitting of large >100 KB changelogs for virtualized `ListView` rendering in `ChangelogModal.qml` to avoid Qt Quick's per-`TextEdit` glyph-node limits), and `CodeSearchViewModel` (multi-repo search and highlight slicing); `tests/unit/settings_qml_unit_tests.cpp` verifies `SettingsModal.openArea("plugins")`, `SettingsPluginsPage.qml`, runtime language refresh, and plugin modals loading.

## Localization (i18n)

- Core plugin catalog summaries (`OfficialPluginCatalog`) and diagnostics/errors emitted by `PluginManagerService`, the capability services/adapters, `NativeExternalProcessRunner`, and `PluginPrebuiltInstaller` remain English UTF-8 in Core/Infrastructure and are listed in `src/desktop/i18n/core_message_catalog.cpp` (`CoreMessages` context).
- `PluginsViewModel`, `CodeStatsViewModel`, `SecretScanViewModel`, `ChangelogViewModel`, and `CodeSearchViewModel` translate Core summaries and errors through `translateCoreMessage()`.
- `AppBootstrap::registerWithQml()` refreshes `PluginsViewModel` immediately after installing the initial `QTranslator` and re-triggers `PluginsViewModel::refresh()` + `CodeStatsViewModel::retranslate()` whenever `SettingsViewModel::languageChanged` fires, so switching between English and Italian updates cached plugin summaries, diagnostics, and chart labels without restarting.
