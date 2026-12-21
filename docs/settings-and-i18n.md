# Settings and localization

Application settings are persisted in the SQLite database and exposed to the UI through a
Settings modal. The UI supports English and Italian, switchable at runtime.

## Layers

| Layer | Path | Namespace | Qt |
|---|---|---|---|
| Core | `src/core/modules/settings/{bo,ports,bl}` | `gf::settings` | No |
| Persistence | `src/infrastructure/persistence/settings/` | `gf::infra::persistence::settings` | No |
| Desktop | `src/desktop/{i18n,services,viewmodels,ui/qml/views}` | desktop | Yes |

## Domain model (`gf::settings::bo`)

- `AppLanguage` - `English` (`en`, default) / `Italian` (`it`); `toCode` / `parseLanguage`.
- `MultiSelectScope` - `SingleBranch` (`single_branch`, default: only commits on the same `--first-parent` line) / `CrossBranch` (`cross_branch`: commits of different branches can be selected and compared).
- `AppSettings` - aggregate with defaults; `hasVisibleHomeColumn()` backs the rule that at least
  one Home column must remain visible.
- `keys::*` (`setting_key.hpp`) - persistent identifiers. They are primary keys in the database:
  never rename an existing key.

### Keys

| Key | Type | Default | Area |
|---|---|---|---|
| `general.language` | `en` / `it` | `en` | General |
| `general.clone_default_parent_folder` | path | empty | General |
| `appearance.theme` | `dark` / `light` | `dark` | Appearance |
| `appearance.home.show_repositories` | bool | `true` | Appearance |
| `appearance.home.show_groups` | bool | `true` | Appearance |
| `appearance.home.show_workspaces` | bool | `true` | Appearance |
| `commits.multi_select_scope` | `single_branch` / `cross_branch` | `single_branch` | Commits |
| `diff.default_view_mode` | `inline` / `split` / `hunk` | `split` | Commits |
| `diff.default_context_lines` | int (negative = whole file) | `10` | Commits |
| `diff.wrap_code` / `diff.wrap_markdown` | bool | `false` / `true` | Commits |
| `diff.markdown_preview` / `diff.svg_preview` | bool | `false` | Commits |
| `diff.sidebar_side` | `left` / `right` | `left` | Commits |
| `history.online_avatars` | bool | `false` | Commits. Privacy: when on, author e-mail addresses are sent to `api.github.com` to find their avatars |
| `tabs.multi_digit_numbers` | bool | `false` | Shortcuts (Repository tabs) |
| `tabs.number_delay_ms` | int, clamped to 200-1000 | `400` | Shortcuts (Repository tabs) |
| `ai.enabled` | bool | `false` (also when invalid) | General. Global AI switch: while off, only this control exists (no AI area, action, service or activity) |
| `ai.default_repository_mode` | `send_with_confirmation` / `local_only` / `disabled` | `send_with_confirmation` | AI (shown only while AI is on) |
| `ai.repository_modes.<repository id>` | same values | absent (default mode) | AI. Exception for one registered repository |
| `ai.provider.kind` | `openai_compatible` \| `openai` \| `gemini` \| `anthropic` (unknown values read as `openai_compatible`) | `openai_compatible` | AI > Provider |
| `ai.provider.base_url` | URL, checked by `EndpointPolicy` when saved and at each use | empty (no provider) | AI > Provider |
| `ai.provider.model` | model id as the endpoint expects it (Gemini: `[A-Za-z0-9._-]` only, it goes in the URL path) | empty | AI > Provider |
| `ai.provider.key` | `v1:<ciphertext>:<salt>:<iv>:<tag>` (CryptoVault, hex) | absent | AI > Provider. Never plain text |
| `ai.provider.key_destination` | base URL the key was saved for | absent | internal: a key is used only for this URL, and saving another URL removes it |
| `ai.local.worker_path` | absolute path of a `gf_llm_worker` the user chose (checked: regular, executable file) | absent (managed worker) | AI > Local engine |
| `ai.local.model` | model id of `LocalEngineCatalog` (unknown ids read as the recommended model) | absent (recommended model) | AI > Local engine |
| `shortcuts.<command id>` | JSON array of portable key texts | absent (default keys) | Keyboard shortcuts |
| `plugins.<plugin id>.*` | per-plugin enabled flag, binary resolution mode, managed/custom paths and options | absent (disabled) | Plugins (see `docs/plugins.md`) |
| `internal.legacy_qsettings_import_done` | bool | `false` | internal |

Invalid or unknown persisted values fall back to the default.

### AI preferences

`AppSettings::ai` (`ai::bo::AiPreferences`) holds the global switch, the default repository mode and the
per-repository exceptions. Every AI entry point asks `ai::bl::AiAccessPolicy` (`effectiveMode`, `allows`)
before it starts, so a direct invocation is refused too when AI is off or the repository forbids the
capability (`LocalAnalysis`, `LocalInference`, `ExternalSend`). `ExternalSend` only means that sending may
be offered: each send still needs its own preview and confirmation. Presets, layouts and imported
profiles never write these keys. UI: Settings > General (switch) and Settings > AI
(`SettingsAiPage.qml`, an area that `SettingsModal` adds last only while AI is on). See
[Phase 7](phase7-ai-assisted-commit-review-workflows.md).

`AppSettings::aiProvider` (`ai::bo::AiProviderSettings`) is the OpenAI compatible endpoint. `SettingsViewModel`
validates the URL (`setAiProviderEndpoint`), `AiProviderViewModel` encrypts the key on a worker and stores only the
encrypted form; the key never goes back to QML, layouts or presets.

### Keyboard shortcuts

Only the customized commands have a row: `shortcuts.tabs.closeAll = ["Ctrl+Shift+Q","Alt+F9"]`, `[]` for a
command left without keys. The core stores the value as is (`AppSettings::shortcutOverrides`, edited with
`setShortcutOverride` / `removeShortcutOverride` / `replaceShortcutOverrides`); it only checks that the id looks
like a catalog id. Everything about keys lives in the desktop `FluxShortcutCatalog`
(`src/desktop/qml/flux_shortcut_catalog.*`, QML singleton `FluxShortcuts`):

- Command ids are persistent keys: never rename one. Unknown ids and unreadable values are ignored on load.
- Each command has a list of alternative keys, one chord each (no `Ctrl+K, Ctrl+S` sequences).
- A key needs Ctrl, Alt or Meta (function keys excepted); copy / cut / paste / select all / undo / redo and
  Alt+F4 are reserved, unless they are the command's own default (`terminal.interrupt` = Ctrl+C).
- A key belongs to one command per context ("window" or a view such as "terminal"). A window key may also be
  used by a view command: the focused view wins (ShortcutOverride). Settings asks before moving a key from
  another command of the same context.
- `AppBootstrap::registerWithQml` links the singleton to `SettingsViewModel` (`shortcutOverrides`), the single
  source of truth; the QML bindings read the reactive `FluxShortcuts.keys[id]` / `FluxShortcuts.labels[id]` maps.
- Import / export: `{"format": "gitflux-shortcuts", "version": 1, "shortcuts": {"<id>": ["Ctrl+K"]}}` with the
  customized commands only. An import replaces all customizations; unknown commands and invalid keys are
  skipped, a file that would bind a key twice in a context is refused as a whole.
- UI: Settings > Keyboard shortcuts (`SettingsShortcutsPage.qml`, recorder `FluxKeyRecorder.qml`: the recording
  ends at the first non-modifier key, Esc cancels, Backspace removes the key) and the read-only cheat sheet
  (`ShortcutCheatSheet.qml`, `app.shortcuts`, Ctrl+/ by default).

## Store port and service

- `ports::ISettingsStore` - raw key/value persistence (`get`, `set`, `getAll`, `remove`) returning
  `std::expected<_, SettingsStoreError>`. Typing and validation are not its concern.
- `bl::SettingsService` - the only entry point for the rest of the application:
  - `loadAll()` returns `AppSettings`; missing or invalid persisted values fall back to defaults,
    and a state with every Home column hidden is repaired (all shown).
  - `setLanguage`, `setCloneDefaultParentFolder`, `setMultiSelectScope`, `setHomeColumnVisible`.
  - `setHomeColumnVisible(column, false)` fails with `LastVisibleHomeColumn` when it would hide
    the last visible column (rule previously enforced in `HomeHubViewModel`).
  - `isLegacyImportDone` / `markLegacyImportDone` back the one-shot `QSettings` import.
- Tests use `tests/unit/support/fake_settings_store.hpp` (in-memory store with a failure switch).

## Persistence

`gf::infra::persistence::settings::SqliteSettingsStore` implements `ISettingsStore` on top of
`SqliteConnection` (reusing `SqliteStatement`, `makeStorageError<>` and `deleteRowById<>`).

### Schema (migration V5)

```sql
CREATE TABLE IF NOT EXISTS app_settings (
    key TEXT PRIMARY KEY,
    value TEXT NOT NULL,
    updated_at_ms INTEGER NOT NULL
);
```

- Key/value storage: adding a setting does not require a schema migration.
- `set` is an upsert and refreshes `updated_at_ms`.
- `SchemaMigrator` now iterates an ordered `kMigrations` table; append a `{version, sql}` entry to
  add a migration.

### Tests

`tests/integration/sqlite_settings_store_integration_tests.cpp` covers CRUD, ordering, UTF-8
values, the service round-trip and the V4 -> V5 upgrade preserving existing data. Shared helper:
`tests/integration/support/migrated_in_memory_db.hpp`.

## Legacy QSettings import

`gf::desktop::LegacySettingsImporter` (`src/desktop/services/legacy_settings_importer.*`) migrates the
preferences that used to live in `QSettings` into the database, once:

| Legacy key | New setting |
|---|---|
| `home/showRepositories` / `showGroups` / `showWorkspaces` | `appearance.home.show_*` |
| `clone/lastDestinationParentFolder` | `general.clone_default_parent_folder` |

- Guarded by the `internal.legacy_qsettings_import_done` flag.
- Imported keys are removed from `QSettings` only after the whole import succeeded; on a storage error
  nothing is removed and the import is retried at the next launch.
- A corrupted legacy state with every column hidden is ignored (defaults are kept).
- Unrelated `QSettings` users (author avatar cache) are not touched.

## SettingsViewModel and wiring

`gf::desktop::SettingsViewModel` (`src/desktop/viewmodels/settings_viewmodel.*`) is a thin QML facade over
`SettingsService`; it holds an `AppSettings` snapshot and contains no validation logic.

| Property | Type | Notes |
|---|---|---|
| `language` | `"en"` / `"it"` | unsupported codes are ignored |
| `availableLanguages` | `[{code, name}]` | names are native (`English`, `Italiano`) and not translated |
| `cloneDefaultParentFolder` | string | trimmed |
| `showRepositories` / `showGroups` / `showWorkspaces` | bool | hiding the last visible column is rejected |
| `multiSelectScope` | `"single_branch"` / `"cross_branch"` | unsupported values are ignored |
| `lastError` | string | cleared by the next successful change |

When a change is rejected the matching `*Changed` signal is still emitted with the unchanged value so
bound controls re-sync.

Composition (`AppBootstrap::initialize`): `SqliteSettingsStore` -> `SettingsService` -> `SettingsViewModel`,
exposed to QML as the `settingsVm` context property and registered as `GitFlux.Desktop.SettingsViewModel`.
`AppBootstrap::settingsViewModel()` / `settingsService()` give access to the other desktop components.

## Single source of truth (QSettings removed from the Home hub)

`HomeHubViewModel` no longer touches `QSettings`. It is linked to the `SettingsViewModel` with
`setSettingsViewModel()` (done in `AppBootstrap`); the glue lives in `home_hub_settings.cpp`:

- Home column visibility: the setters delegate to `SettingsViewModel` (validation in `SettingsService`),
  and the hub updates its cache from the settings signals. Without a linked settings object the hub
  keeps the values in memory and still refuses to hide the last visible column.
- `lastCloneDestinationPath` is the `general.clone_default_parent_folder` setting: it is updated after
  each clone and can be edited in the Settings modal. When empty, the parent folder of the first
  registered repository is suggested.
- `BranchManagerViewModel::allowCrossBranchMultiSelect` starts from `commits.multi_select_scope` and follows
  later changes of that setting (wired in `AppBootstrap::linkMultiSelectScope`). The selection banner can
  still switch the mode for the current session.
- `ThemeManager` starts from `appearance.theme` and follows later changes (wired in
  `AppBootstrap::linkTheme`); `main.cpp` keeps the `QGuiApplication` palette in sync with the active theme.
- `AppBootstrap::importLegacySettings` runs the legacy import before the ViewModels are created; it is
  skipped for the in-memory database used by tests so the real user `QSettings` are never modified.

## Localization (i18n)

English is the **source language** of the code: every user-visible string is written in English inside
`qsTr()` (QML) or `tr()` / `QCoreApplication::translate()` (C++). English therefore needs no `.ts` file and
no translator; Italian ships as `src/desktop/translations/git_flux_it.ts`, compiled to
`:/i18n/git_flux_it.qm` and embedded in the executable by `qt_add_translations` (see `CMakeLists.txt`).

### LanguageManager (`src/desktop/i18n/language_manager.*`)

- `apply(AppLanguage)` removes the installed `QTranslator`, installs the one for the new language (none for
  English), records `currentLocale()` (without mutating global `QLocale::setDefault()`, which is not thread-safe
  when worker threads are active) and calls `QQmlEngine::retranslate()` so every `qsTr()` binding is
  re-evaluated: switching language needs no restart.
- The translator comes from an injectable `TranslatorFactory` (default: `resourceTranslatorFactory()`), which
  keeps the manager unit-testable without `.qm` files. A missing translation falls back to the source text.
- `detectSystemLanguage()` returns Italian for Italian system locales and English otherwise.

### Which language is used

1. First run (no stored value): the system language is detected and **stored** in the database
   (`SettingsService::isLanguageConfigured()` tells whether a value exists). Skipped for the in-memory test database.
2. Later runs: the stored `general.language` value.
3. `AppBootstrap::registerWithQml` creates the manager, applies the language **before any QML is loaded**,
   refreshes ViewModels that cache Core-translated strings (`PluginsViewModel::refresh()`), and follows
   `SettingsViewModel::languageChanged` (also invoking `PluginsViewModel::refresh()` and
   `CodeStatsViewModel::retranslate()` on runtime switches).

### Workflow

- Add or change a string: wrap it in `qsTr()` / `tr()` (English text).
- Update the catalogs: build the `update_translations` target (runs `lupdate` over the target sources) and
  translate the new entries in `git_flux_it.ts` (Qt Linguist or a text editor).
- Add a language:
  1. add the value to `AppLanguage` (`app_language.hpp`: enum, `kSupportedLanguages`, `toCode`),
  2. add its native name in `SettingsViewModel` and its locale in `LanguageManager::localeFor`,
  3. create `git_flux_<code>.ts` and list it in `TS_FILES` in `CMakeLists.txt`.

## Settings UI

`SettingsModal` is instantiated once in `main.qml` (bound to the `settingsVm` context property) and can be
opened from anywhere: the gear button in the Home top bar (`HomeTopBar` → `HomeHubView.settingsRequested`),
the gear button in the session tab bar (`SessionTabBar` → `WorkspaceSessionView.settingsRequested`) and the
`Ctrl+,` shortcut.

| File (`src/desktop/ui/qml/views`) | Role |
|---|---|
| `SettingsModal.qml` | Dialog: sidebar of areas + one page per area (`FluxModalBackground/Header/Footer`) |
| `SettingsNavItem.qml` | Sidebar entry |
| `SettingsSection.qml` | Titled card grouping rows |
| `SettingsRow.qml` | Title + description on the left, the control on the right |
| `SettingsGeneralPage.qml` | Language, default clone folder |
| `SettingsAppearancePage.qml` | Color theme (dark / light), Home sections visibility |
| `SettingsCommitsPage.qml` | Multi-commit selection scope (single branch / cross-branch) |
| `FluxSegmentedControl.qml` | New shared single-choice control (reusable outside settings) |
| `FluxUiUtils.js` | New `urlToLocalPath` / `localPathToUrl` helpers (Windows-aware) for folder dialogs |

Pages only talk to `settingsVm`; they use the shared `Flux*` controls and `FluxTheme` tokens.

### Adding a setting or an area

- New setting: add a key (`setting_key.hpp`), a field in `AppSettings`, load/validate it in
  `SettingsService`, expose it in `SettingsViewModel`, then add a `SettingsRow` to a page.
- New area: create `Settings<Name>Page.qml`, list it in `CMakeLists.txt`, append an entry to
  `SettingsModal.areas` and the page to its `StackLayout` (same order).

### Translations

All new UI strings are English `qsTr()` calls; the Italian translations of the settings UI are in
`git_flux_it.ts`. Note: the Home top bar still has Italian literals until the string-extraction tasks.

### Tests

`tests/unit/settings_qml_unit_tests.cpp` loads the modal and pages in an offscreen window and drives them
with real mouse clicks (language switch end to end, Home columns incl. the "last visible" rule,
multi-select scope). `tests/unit/support/qt_test_app.hpp` now also sets `QML2_IMPORT_PATH` when
unset, so QML tests run without extra environment setup.

## String extraction status and the message layers

All user-visible text is English in the source and translated through the Italian catalog
(`git_flux_it.ts`, currently 1065 entries, none unfinished):

| Layer | How it is translated |
|---|---|
| QML (`src/desktop/ui/qml`) | `qsTr("... %1 ...").arg(value)`; never concatenate translated fragments |
| Desktop C++ (`viewmodels`, `services`) | `QCoreApplication::translate("<Class>", "...")` (works in lambdas and worker threads) |
| Core / infrastructure (Qt-free) | English text only; translated by the desktop through `translateCoreMessage()` |

`lupdate` scans the QML files, `main.cpp` and the `gf_desktop_viewmodels` sources (`qt_add_translations SOURCES`
in `CMakeLists.txt`), so a string added in any of them is picked up by the `update_translations` target.

### Core messages (`src/desktop/i18n/core_message_*`)

The core cannot depend on Qt, so its messages (validation errors, persistence errors, terminal completion texts)
are English. `core_message_catalog.cpp` lists them with `QT_TRANSLATE_NOOP("CoreMessages", ...)` so `lupdate`
extracts them, and `translateCoreMessage()` applies them at display time:

1. exact match of the whole message;
2. otherwise the longest registered *prefix* followed by a dynamic part (`"Group not found: " + id`);
3. `"Unable to <action>: <details>"` translates the action phrase separately;
4. anything else (for example raw git output) is returned unchanged.

When you add or change a message in `src/core` or `src/infrastructure` that can reach the UI, add it to the
catalog (as exact or prefix) and translate it in the `.ts` file. `tests/unit/core_message_translator_unit_tests.cpp`
covers the mechanism.

### Strings that must stay Italian

`src/infrastructure/git/native/*_ops.cpp` match the **localized output of git** (for example `"esiste già"`,
`"non trovato"`) next to the English patterns. Those literals are data, not UI text: do not translate them.

### Tests

- `tests/unit/translations_catalog_unit_tests.cpp` guards the catalog: no unfinished/vanished entries, identical
  `%n` placeholders in source and translation, no duplicates.
- UI tests that look at visible text use the English source strings.

## Build notes

`gf_deploy_runtime_dlls` (CMake) copies the runtime DLLs next to each executable on Windows. OpenSSL DLLs are
deduplicated by real path and file name (a compiler-found OpenSSL such as an Anaconda one is reachable through
several equivalent paths), and targets without shared-library dependencies skip the copy step.
