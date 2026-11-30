# UI icons

Git Flux uses one monochrome icon set, **Lucide v0.460.0** (ISC license, see
`src/desktop/ui/qml/icons/LICENSE-lucide.txt`). Icons are tinted with theme colors, so they follow the
dark / light theme and the enabled / hovered / disabled states. Emoji and Unicode symbols are not used as icons.

How icons are drawn (chosen with `gf_bench_ui_icons`, see `docs/performance/ui-icons-windows.md`):

- **Single-color icons** (almost all) are glyphs of `icons/lucide-icons.ttf`, a subset of the Lucide icon font
  with only the glyphs of the catalog (family `lucide`, registered once per process by
  `FluxIconProvider::install`). `FluxIcon` is a `Text`: an icon costs about as much as a text label and glyphs are
  shared through the font cache. Grayscale antialiasing (`Text.QtRendering`) avoids ClearType color fringes.
- **Two-color icons** are SVGs rendered by the C++ image provider (see below), created only when needed.

## Using an icon

Views refer to icons by **app icon names** (`close`, `branch`, `stash`, `file-added`, ...), never by file name.
The catalog `FluxIcons` (C++ singleton `FluxIconCatalog`, `src/desktop/qml/flux_icon_catalog.cpp`, available in QML with
`import GitFlux.Native`) maps each name to its glyph and to its SVG.

| Where | How |
|---|---|
| Standalone | `FluxIcon { name: "branch"; size: 14; color: theme.textSecondary }` |
| Icon button | `FluxIconButton { iconName: "close" }` |
| Button with label | `FluxActionButton { iconName: "push"; text: qsTr("Push") }` |
| Menu item | `FluxMenuItem { iconName: "delete"; destructive: true; text: qsTr("Delete branch...") }` |
| Dialog header | `FluxModalHeader { iconName: "tag"; titleText: qsTr("Create new tag") }` |
| Split / pill buttons | `FluxSplitButton { iconName: "pull" }`, `RichPreviewPillButton { iconName: "zoom-in" }` |

### Two colors

`FluxIcon { name: "file-added"; color: theme.textSecondary; accentColor: theme.success }` paints the elements
marked `data-layer="accent"` in the SVG with `accentColor` and the rest with `color`. Without `accentColor`
(the default), with an accent equal to `color` or on a disabled icon, the icon stays single-color.

- Single-color icons are font glyphs (cheapest path). Two-color icons are rendered by the C++ image provider
  `FluxIconProvider` (`image://fluxicon/...`) into a `FluxIconDuoImage` created on demand; the provider and the
  icon font are installed by `AppBootstrap::registerWithQml` (`FluxIconProvider::install(engine, fontPath)` for
  other engines, e.g. tests and benchmarks that load the QML from the source tree).
- Icons with an accent layer today: `branch-create`, `file-added`, `file-deleted`, `success`, `error`, `warning`.
- To add one, mark the elements in the bundled SVG: `<path d="..." data-layer="accent" />`.

Guidelines:

- Keep icons neutral (`textSecondary` / `textMuted`) and use color only when it carries meaning:
  `success` for added, `danger` for deleted / conflicts / destructive actions, `warning` for modified,
  the group color for group items, the accent for primary actions.
- Labels never contain the icon: translators only see the text.
- Data coming from C++ carries icon names in dedicated fields (`iconName`, `trailingIconName` on graph badges,
  `LanguageInfo::icon` for language families), never inside display strings.
- Typographic characters inside sentences are fine: arrows in "A → B" or "↑↓ navigate", `×` in
  "800 × 600 px", the minus sign, `≤`.

## Adding an icon

1. Pick the Lucide icon (https://lucide.dev, same version as above) and copy its SVG into
   `src/desktop/ui/qml/icons/`.
2. Add an app-level name to the table in `src/desktop/qml/flux_icon_catalog.cpp` (describe the meaning, not the drawing: `stash-pop`, not `archive-restore`).
3. List the SVG in the `RESOURCES` of `qt_add_qml_module` in `CMakeLists.txt`.
4. Regenerate the font subset and the glyph table (`pip install fonttools`, Lucide package of the same version):
   `python tools/icons/update_icon_font.py <lucide-static>/package` → `icons/lucide-icons.ttf`,
   `src/desktop/qml/flux_icon_glyphs_generated.hpp`.

## Tests

`tests/unit/flux_icons_unit_tests.cpp` checks that:

- every catalog entry has its SVG and its glyph in the icon font, and `FluxIcon` draws it with the `lucide` family;
- every icon name written in the QML (`iconName:` / `...IconName:` properties, `name:` inside `FluxIcon`,
  `return "..."` inside `...IconName` functions and blocks) exists in the catalog;
- the language icon names produced by the core exist in the catalog;
- no QML file uses emoji or Unicode symbols as icons, nor draws icons as text through `iconText`.
