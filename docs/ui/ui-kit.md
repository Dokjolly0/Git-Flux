# UI kit conventions (`src/desktop/ui/qml`)

Rules for the shared `Flux*` controls and the patterns the views must follow. Each rule exists because breaking
it caused a bug; the test that guards it is named next to it.

## Mouse handling

- **Row hover never covers the row's buttons.** A full-size `MouseArea` declared after the content sits on top
  and takes presses and hover from the buttons below it (`propagateComposedEvents` does not forward presses).
  For a hover-only highlight use a passive `HoverHandler { id: rowHover }` and bind to `rowHover.hovered`: it
  never grabs the mouse and costs less than a `MouseArea`.
  Test: `tests/unit/manager_modals_qml_tests.cpp`.

## Dialogs

- **`FluxConfirmDialog` closes itself** when the user confirms, then emits `confirmed()`. Handlers only run the
  action; they must not call `close()`.
- `cancelled()` is emitted whenever the dialog closes without a confirmation (Cancel, X, Escape, click outside).
- The header is red only when `destructive: true`.
  Test: the "Reset all" flow in `tests/unit/settings_qml_unit_tests.cpp`.

## Colors and readability

- `FluxTheme.readableOn(fg, bg)` returns `fg` when its WCAG contrast on `bg` is at least 3:1 (bold UI labels),
  otherwise white or near-black, whichever reads better. Translucent backgrounds are composed over
  `surfaceElevated`.
- `FluxActionButton` draws `shownTextColor` / `shownHoverTextColor` (and the icon equivalents): the requested
  colors passed through `readableOn` for the background of that state. A caller can ask for any color; the button
  never draws an unreadable label.
- Still pick the semantic color yourself: on a tint (`dangerBg`, `successBg`, `warningBg`) use the matching
  `*Text` color, on a solid fill (`danger`, `success`, `accentBlue`) use `selectionText`. The fallback is a safety
  net, not a style.
  Test: `tests/unit/theme_contrast_qml_tests.cpp` instantiates every view in the dark and light themes and checks
  every `FluxActionButton` in its normal and hover state.

## Paths and URLs

- File and folder pickers hand over URLs. Convert them only with the `UiUtils` singleton (`import GitFlux.Native`):
  `UiUtils.urlToLocalPath(url)` and `UiUtils.localPathToUrl(path)`. They handle Windows drives, UNC hosts and
  percent-encoding (`#`, `%`, spaces). Never build `"file://" + path` or slice the URL by hand.
  Test: `tests/unit/ui_utils_unit_tests.cpp` (helpers and a scan of every QML/JS file).

## Calls into ViewModels

- A method called from QML must be `Q_INVOKABLE` or a slot of the ViewModel it is called on; otherwise the click
  throws a `TypeError` and does nothing. `tests/unit/qml_viewmodel_api_unit_tests.cpp` scans the QML for calls on
  `diffViewer`, `branchManager`, `sessionVm`, `workspaceSessionVm`, `workingTree`, `stashManager`,
  `conflictResolver` and `homeHubVm`.
- `Connections` may use a property-change handler (`onActiveTabIndexChanged`) even when the C++ `NOTIFY` signal has
  another name (`activeTabChanged`): QML maps it to the property's notify signal.

## Theme object

- Views use the `Theme` singleton (`src/desktop/ui/qml/themes/Theme.qml`, declared in `themes/qmldir`):
  `readonly property FluxTheme theme: Theme`. Never create `FluxTheme {}`: each instance carried ~50 bindings to
  `gfTheme`, and every button, card and list delegate used to make its own.
- Test: `tests/unit/theme_contrast_qml_tests.cpp` ("Views share the Theme singleton...").
