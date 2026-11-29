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
