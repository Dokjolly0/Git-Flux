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
