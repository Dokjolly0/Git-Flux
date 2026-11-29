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
- `MultiSelectViewMode` - `Total` (`total`, default) / `ByCommit` (`by_commit`).
- `AppSettings` - aggregate with defaults; `hasVisibleHomeColumn()` backs the rule that at least
  one Home column must remain visible.
- `keys::*` (`setting_key.hpp`) - persistent identifiers. They are primary keys in the database:
  never rename an existing key.

### Keys

| Key | Type | Default | Area |
|---|---|---|---|
| `general.language` | `en` / `it` | `en` | General |
| `general.clone_default_parent_folder` | path | empty | General |
| `appearance.home.show_repositories` | bool | `true` | Appearance |
| `appearance.home.show_groups` | bool | `true` | Appearance |
| `appearance.home.show_workspaces` | bool | `true` | Appearance |
| `commits.multi_select_view_mode` | `total` / `by_commit` | `total` | Commits |
| `internal.legacy_qsettings_import_done` | bool | `false` | internal |

Invalid or unknown persisted values fall back to the default.

## Store port and service

- `ports::ISettingsStore` - raw key/value persistence (`get`, `set`, `getAll`, `remove`) returning
  `std::expected<_, SettingsStoreError>`. Typing and validation are not its concern.
- `bl::SettingsService` - the only entry point for the rest of the application:
  - `loadAll()` returns `AppSettings`; missing or invalid persisted values fall back to defaults,
    and a state with every Home column hidden is repaired (all shown).
  - `setLanguage`, `setCloneDefaultParentFolder`, `setMultiSelectViewMode`, `setHomeColumnVisible`.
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
| `multiSelectViewMode` | `"total"` / `"by_commit"` | unsupported values are ignored |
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
- `BranchManagerViewModel::multiSelectViewMode` starts from `commits.multi_select_view_mode` and follows
  later changes of that setting (wired in `AppBootstrap::linkMultiSelectViewMode`). The commit panel can
  still switch the mode for the current session.
- `AppBootstrap::importLegacySettings` runs the legacy import before the ViewModels are created; it is
  skipped for the in-memory database used by tests so the real user `QSettings` are never modified.
