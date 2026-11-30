# UI icons

Git Flux uses one monochrome SVG icon set, **Lucide v0.460.0** (ISC license, see
`src/desktop/ui/qml/icons/LICENSE-lucide.txt`). Icons are tinted with theme colors, so they follow the
dark / light theme and the enabled / hovered / disabled states. Emoji and Unicode symbols are not used as icons.

## Using an icon

Views refer to icons by **app icon names** (`close`, `branch`, `stash`, `file-added`, ...), never by file name.
The catalog `src/desktop/ui/qml/views/FluxIcons.js` maps each name to its SVG.

| Where | How |
|---|---|
| Standalone | `FluxIcon { name: "branch"; size: 14; color: theme.textSecondary }` |
| Icon button | `FluxIconButton { iconName: "close" }` |
| Button with label | `FluxActionButton { iconName: "push"; text: qsTr("Push") }` |
| Menu item | `FluxMenuItem { iconName: "delete"; destructive: true; text: qsTr("Delete branch...") }` |
| Dialog header | `FluxModalHeader { iconName: "tag"; titleText: qsTr("Create new tag") }` |
| Split / pill buttons | `FluxSplitButton { iconName: "pull" }`, `RichPreviewPillButton { iconName: "zoom-in" }` |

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
2. Add an app-level name to `FluxIcons.js` (describe the meaning, not the drawing: `stash-pop`, not `archive-restore`).
3. List the SVG in the `RESOURCES` of `qt_add_qml_module` in `CMakeLists.txt`.

## Tests

`tests/unit/flux_icons_unit_tests.cpp` checks that:

- every catalog entry has its SVG and `FluxIcon` renders it;
- every icon name written in the QML (`iconName:` / `...IconName:` properties, `name:` inside `FluxIcon`,
  `return "..."` inside `...IconName` functions and blocks) exists in the catalog;
- the language icon names produced by the core exist in the catalog;
- no QML file uses emoji or Unicode symbols as icons, nor draws icons as text through `iconText`.
