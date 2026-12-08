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
- **Platforms without an upstream prebuilt asset** (e.g., macOS Apple Silicon `macos-arm64` in v12.1.2) default automatically to `SystemPath` (`PATH` discovery, e.g., `brew install tokei`) or `CustomPath`.
- **Execution:** `tokei --output json [--hidden] [--exclude <pattern>...] -- <repositoryPath>` run directly without a shell; output is parsed by the zero-dependency streaming C++23 `TokeiJsonParser`.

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

## Testing

- **Core unit tests (Zero-Qt):** `tests/unit/plugins_core_unit_tests.cpp` covers `OfficialPluginCatalog`, `PluginOrigin::ThirdParty` policy rejection, binary resolution (`Managed`, `SystemPath`, `CustomPath` with non-ASCII UTF-8 paths), `PluginSettingsCodec`, `TokeiJsonParser` (UTF-8, surrogate pairs, `"Total"` deduplication, depth limit, malformed JSON), `TokeiCodeStatsAdapter` argument safety (`--`), and `CodeStatsService` Markdown formatting.
- **Infrastructure integration tests:** `tests/integration/plugins_infra_integration_tests.cpp` covers `NativeExternalProcessRunner` (real process execution, stderr/non-zero exit capture, `maxOutputBytes` cap, cooperative `std::stop_token` cancellation, and CWE-427 safe `PATH` lookup).
- **Desktop installer & ViewModel tests:** `tests/unit/plugins_viewmodel_unit_tests.cpp` covers `PluginPrebuiltInstaller` (HTTPS allowlist, Zip-Slip member validation, SHA-256 match/mismatch, atomic install/uninstall, ThirdParty rejection), `PluginsViewModel` (async install/uninstall lifecycle, binary modes, Tokei options), and `CodeStatsViewModel` (async analysis, filtering, sorting, missing-binary state, stale-response discard).
