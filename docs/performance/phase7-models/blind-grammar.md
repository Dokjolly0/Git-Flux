## Case 1: 04e595c

### A

```text
fix(desktop): auto-open repo picker drawer, add validation warnings and interactive feedback for clone button
```

### B

```text
feat(desktop): added logic for clone repository modal with target URL and目录

src/desktop/ui/qml/views/CloneRepositoryModal.qml
-        showRepoPicker = false;
+        showRepoPicker = (root.profilesVm && root.profilesVm.activeProfileId !== "url");
--
-            root.profilesVm.selectProfile("github");
+            root.profilesVm.selectProfile("bitbucket");
+            showRepoPicker = true;
--
-                                        root.showRepoPicker = false;
+                                        urlField.text = "";
+                                        root.showRepoPicker = (modelData.id !== "url");
--
-                                                    urlField.text = model.activeCloneUrl;
```

### C

```text
feat: Add inventory with added and removed lines per file, then ex

feat: Add inventory with added and removed lines per file, then excerpts.
```

### D

```text
fix(desktop): update clone repository modal to handle url selection and cl

The CloneRepositoryModal.qml file has been updated to improve the handling of URL cloning.

- The showRepoPicker is now set based on the active profile ID and whether a repository is
  selected.
- The URL field is updated to use the active clone URL or a fallback URL if it's empty.
- A warning message is added when no repository is selected in provider mode.
- The clone button's enabled state and color have been updated to reflect the current
  state of the URL and repository selection.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 2: 075d19c

### A

```text
feat(ui): add navigateCommandHistory function to TerminalDockPanel.qml

Add function navigateCommandHistory to TerminalDockPanel.qml to handle command history
navigation and completion in the terminal view.
```

### B

```text
feat(terminal): add test for terminal dock panel focus behavior on command历史

This commit adds a test case for the terminal dock panel's focus behavior when interacting
with command history and clipboard operations. The test ensures that pressing
Ctrl+V (paste) and Up/Down arrows correctly jumps focus to the command input
field, while maintaining the correct focus behavior when interacting with the
output text area.
```

### C

```text
fix(terminal): restore prompt focus on output click and forward Ctrl+V and Up/Down
```

### D

```text
feat: terminal-viewmodel-unit-tests refactor
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 3: 0981a53

### A

```text
fix(ui): add hover handling to group chips

--
```

### B

```text
feat: added and removed lines in the inventory, then excerpts.
```

### C

```text
fix(tabs): keep the group close button still under the mouse

The group chip showed its chevron and close button only while its
MouseArea had the mouse. Over the close button (a MouseArea on top) the
chip's MouseArea lost the hover: the chevron hid, the chip shrank and
the close button slid away from the cursor, so an expanded group could
not be closed. At the chip's edge this looped, the chip growing and
shrinking on its own.

- The chip's hover comes from a HoverHandler, which keeps it over the
  close button too.
- The chevron and the close button keep their room and only fade in, so
  the chip never changes width under the cursor; the hidden close button
  takes no clicks.

A QML test with a fake session hovers the chip, moves onto the close
button and clicks it: it failed on the old chip (button moved, width
changed) and passes now.
```

### D

```text
feat(ui): add hover handler for group chip in session tab bar

Add a hover handler to the group chip in the session tab bar to allow
hovering over the close button without moving the chip. This ensures
the close button remains in place under the mouse, improving the
user experience when interacting with grouped tabs.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 4: 0b65abd

### A

```text
fix(ui): mask author avatar images into true circles using Canvas destination-out

- Fix square profile images overflowing rounded avatar Rectangles in Qt Quick, where 'clip: true' only clips to the axis-aligned bounding box and ignores 'radius'
- Keep QML Image elements visible so Qt Quick Scene Graph textures render directly without blanking the avatar interior
- Add a Canvas overlay using 'destination-out' composite mode to punch a transparent circular cutout over the background mask and stroke the circular border ring
- Apply consistently to the 36x36 Commit Details author card, 22x22 Commit Graph node avatars (adapting dynamically to row selection/hover states), and 16x16 Diff Viewer blame avatars
```

### B

```text
feat(desktop): add corner masks for commit history, diff viewer, and blame

Added corner masks with background and ring colors to improve visual
differentiation of rows in the commit history, diff viewer, and blame
panels. The masks are drawn using canvas elements with custom painting
logic to support different color schemes and hover/select states.
```

### C

```text
style: add-excerpt, add-removed-lines, add-diff-viewer, add-commit-

-
```

### D

```text
fix(desktop): add canvas elements for mask and blame avatar images
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 5: 0ebe325

### A

```text
fix(history): reject values that git would read as options

Reject values that start with '-' in git operations, as they may be parsed as options by
git. This aligns with git's rules for ref names, remote names, and other values that
end up where git parses options. The change adds validation to reject such values
and updates tests to ensure compliance with git's behavior.
```

### B

```text
fix: src/core/modules/git/bl/git_remote_merge_service.cpp, src/./

fix: src/core/modules/git/bl/git_validation.cpp, src/infrastructure/git/native/native_git_

fix: src/infrastructure/git/native/native_git_blob_ops.cpp, src/infrastructure/git/native/
```

### C

```text
feat(core-git): add validation for git arguments and handle option-like vals

docs/security.md
+## Arguments passed to git
--
+Branch, tag and remote names, URLs and revisions reach git as command-line arguments. A
+value starting with `-` would be parsed as an option: `--upload-pack=<cmd>` as a URL or
+remote runs a command, `--output=<file>` as a revision makes `git diff`/`git show` write
+a file.
--
+- Every `NativeRepositoryGitOps` operation that receives such a value calls `detail::rej
+ectOptionLike(...)` (`src/infrastructure/git/native/native_git_ops_internal.hpp`) before
+running git and fails with `InvalidOperation`. The only option accepted as a value is `--
+all` as a `git log` range.
--
```

### D

```text
fix(security): refuse git arguments that look like options

URLs, remote and branch names, tags and revisions went to git with no
"--" and no check: a value starting with '-' became an option, e.g. a
clone URL or remote "--upload-pack=<cmd>" runs a command, a revision
"--output=<file>" makes git diff/show write a file (audit CRIT-07).

- detail::rejectOptionLike(): every NativeRepositoryGitOps operation
  taking such values refuses one that starts with '-' (InvalidOperation)
  before running git: clone, fetch, pull, push, merge, remote add/remove/
  set-url, branch create/checkout/delete/rename, tag create/delete,
  rebase, cherry-pick, reset, revert, reword, worktree, commit files,
  commit/range/line diffs, multi-commit changes, log ranges (except
  "--all"), file history, line history, blame, blobs
- "--" before the positional arguments of clone, fetch, pull, push and
  merge; clone destination and worktree path passed as UTF-8
- isValidRefName follows check-ref-format for components (".hidden",
  "x.lock/y" refused); isValidRemoteName refuses a leading '-'
- docs/security.md: section on git arguments
- Tests: integration test feeding hostile values to 23 operations (all
  refused, no file created, "--all" still works); ref/remote name rules
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 6: 0fc0f89

### A

```text
fix(desktop): ensure qml viewmodel methods are invokable

The changes add Q_INVOKABLE attributes to several viewmodel methods to ensure they can be
called from QML. This is necessary because QML cannot directly invoke regular
slots or methods, and these methods are used by various QML components like
DiffToolbar and MarkdownToolbar. The test now verifies that all QML calls to
viewmodel methods are properly marked as invokable.
```

### B

```text
fix(diff): make the setters called from QML invokable again

834d628 removed Q_INVOKABLE from DiffViewModel property setters that the
QML still calls as functions, so the calls threw a TypeError and did
nothing: the Markdown diff/preview switch, the SVG code/preview switch,
the view mode selector, the context lines menu and the Markdown rich
diff toggle. Restore Q_INVOKABLE on setViewMode, setContextLines,
setMarkdownRendered, setShowMarkdownRichDiff and setRichPreviewRendered.

Add a test that scans the QML for diffViewer.x(...) and
branchManager.x(...) calls and checks each one is invokable.
```

### C

```text
feat: added and removed lines in inventory, excerpts
```

### D

```text
feat(desktop): add property setters as functions from QML

docs: add documentation for Q_INVOKABLE setters in diff_viewmodel.hpp

feat(desktop): add Q_INVOKABLE setters in qml_viewmodel_api_unit_tests.cpp
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 7: 00096d7

### A

```text
feat(desktop): add group workspace association features and tests
```

### B

```text
fix(home): resolve top bar pills overlap and drag-and-drop grab across columns with group-to-workspace drag support
```

### C

```text
feat(desktop): add group management to home hub view model
```

### D

```text
feat: add group workspace model changes
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 8: 031b2d0

### A

```text
feat(terminal): add per-tab color customization

Allows users to assign a custom accent color to individual terminal tabs. This color is reflected in the tab's UI elements (e.g., dot, border, background) and dynamically applied to parts of the active terminal's prompt (e.g., repo name, branch chip, command border), enhancing visual distinction and personalization.
```

### B

```text
feat: add color palette and tab color customization features
```

### C

```text
feat(terminal): add per-tab color customization with palette and dialog

Added support for per-tab color customization in the terminal viewmodel. This includes a
color palette with multiple options, a tab color dialog to select colors, and API methods
to set tab colors programmatically. The changes also include tests to verify the
color customization functionality.
```

### D

```text
feat(ui): add tab color settings and preview in terminal dock panel

feat(ui): add tab color settings and preview in terminal dock panel
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 9: 0728880

### A

```text
feat(terminal): update lupdate configuration for C++ and QML sources
```

### B

```text
refactor(terminal): adjust lupdate configuration and fix translation files

Adjust lupdate configuration to correctly include header files and fix translation files
- Update CMakeLists.txt to properly configure lupdate for QML files and C++ ViewModels
- Fix translation files to ensure proper line numbers and context for translation tools
- Update description in SettingsTerminalPage.qml to correctly handle backslash in command
- Fix translation strings for terminal settings and history features
```

### C

```text
feat: add inventory with added and removed lines per file, then ex

feat: add inventory with added and removed lines per file, then excerpts.
```

### D

```text
fix(i18n): make lupdate keep the existing translations and translate the terminal settings

Running the update_translations target marked about thirty existing translations unfinished or vanished, so the .ts file had to be edited by hand. Causes:
- The C++ of the ViewModels was passed to qt_add_translations as plain SOURCES, read with the top-level project's include paths, which lack src/.
- Without the class headers, lupdate filed the strings of some classes (FluxShortcutCatalog, PluginsViewModel, ChangelogViewModel, CodeSearchViewModel, CodeStatsViewModel, SecretScanViewModel) under the bare class name instead of gf::desktop::Name, the context tr() uses at runtime.
- With no SOURCE_TARGETS, lupdate also scanned every other target, tests included, and picked up a "Test" context from a unit test.

Scan git_flux and gf_desktop_viewmodels through SOURCE_TARGETS, so each source is read with its own target's include paths, and keep only the QML files as extra SOURCES. lupdate now finds the 1671 strings in their right contexts. A second run leaves the file unchanged.

Add the Italian translations of the Opening, Shell, Appearance and Behaviour sections of Settings > Terminal. Pass the backslash of "a trailing \" as an argument, because lupdate drops it from the source text, which would then never match at runtime. Remove the vanished "%1 • %2 ms" entry, whose source no longer exists.

lrelease: 1671 translations, all finished.

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 10: 07d6210

### A

```text
fix(desktop,git): add avatar logic to commit history model

Add avatar logic to commit history model to handle email-to-GitHub-avatar cache and
resolve missing avatars from GitHub.
```

### B

```text
feat(history,diff): resolve author avatars by email correlation and GitHub API lookup

- Add a thread-safe in-memory and QSettings-persisted email-to-GitHub-avatar cache (CommitHistoryListModel::cachedAvatarForEmail / cacheAvatarForEmail) shared between CommitHistoryListModel and DiffViewModel.

- Index email-to-handle mappings across commit history in CommitHistoryListModel::indexAvatarsFromCommits() so commits signed with a full name (e.g. 'Alex Violatto') automatically resolve to the author's GitHub avatar when the same email is associated with a GitHub handle.

- Add non-blocking GitHub commit search lookup by author email (CommitHistoryListModel::resolveMissingAvatarsFromGitHub()) for uncached emails and emit dataChanged() to refresh both the commit graph list and the selected commit detail pane in CommitHistoryPanel.qml.

- Ignore the generic 'GitHub <noreply@github.com>' web-flow committer when resolving author avatars, and add unit test coverage in gf_viewmodels_tests.
```

### C

```text
feat(desktop): add avatar caching for commit authors and committers

Added avatar caching functionality to commit history list model, which
fetches and caches GitHub avatars based on email addresses. This improves
performance by reducing network requests and provides consistent avatar
display for commits. The changes include adding avatar caching logic,
modifying commit history model to use cached avatars, and updating unit
tests to verify the new functionality.
```

### D

```text
fix: desktop,commit_history_list_model: add and remove lines, add

fix: desktop,commit_history_list_model: add and remove lines, add
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 11: 0935238

### A

```text
fix(terminal): detect no-echo password prompts via PTY and mask input in prompt bar

- Add PTY capability to inspect terminal echo state (`isPasswordPrompt`/`echoesStdin`) on POSIX systems.
- Introduce `onPasswordPromptChanged` callback and `isPasswordMode` property in the terminal session view model and QML prompt bar.
- Automatically switch input echo mode to password masking when a prompt disables echo (e.g. sudo/ssh passwords) and clear drafts securely without leaking secrets.
- Add integration and unit tests verifying PTY password prompt detection and masking behavior.
```

### B

```text
fix: ui: terminal_prompt_bar_mode_changes
```

### C

```text
fix(ui): add password prompt handling in terminal session viewModel

--
```

### D

```text
refactor(ui): add password prompt support to terminal prompt bar

Added support for detecting and handling password prompts in the terminal prompt bar. This
includes new properties and signals to track password prompt state, updated UI elements
to reflect password mode, and modified input handling to suppress completion suggestions
during password entry. The changes also include new test cases to verify password prompt
behavior on POSIX systems.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 12: 09a5f30

### A

```text
test(terminal): wire CMake targets and add unit, integration and MVVM test suites

- Wire Core terminal sources into gf_application, add Zero-Qt gf_terminal_native static library, link desktop ViewModels and QML modules, and register new test files in CMakeLists.txt.
- Add Zero-Qt unit tests (tests/unit/terminal_unit_tests.cpp) covering ANSI SGR/progress parsing, command-line tokenization, Git help/alias/option parsing, and progressive letter-by-letter Git command/flag/context completion.
- Add integration tests (tests/integration/terminal_integration_tests.cpp) verifying real Git command/flag discovery (100+ commands) and NativeTerminalProcessRunner streaming output for direct Git and shell invocations.
- Add MVVM tests (tests/unit/terminal_viewmodel_unit_tests.cpp) verifying multi-tab per-repo isolation, persistent cd, progressive completion chaining, and asynchronous Git execution signals.
```

### B

```text
feat(ui): add terminal-related files and update build configuration

add_library(gf_terminal_native STATIC
        src/infrastructure/terminal/native_terminal_process_runner.cpp
)
target_include_directories(gf_terminal_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_terminal_native PUBLIC gf_application)
gf_apply_compiler_warnings(gf_terminal_native)

add_library(gf_terminal_native STATIC
        src/core/modules/terminal/bl/ansi_parser.cpp
        src/core/modules/terminal/bl/command_line_tokenizer.cpp
        src/core/modules/terminal/bl/git_catalog_service.cpp
```

### C

```text
feat(ui): add terminal support and tests

Added terminal native library and related UI components, along with integration and unit
tests for git catalog service, ansi parser, command line tokenizer, and terminal
session viewmodel. The changes include new qml views, test files, and
implementation files for terminal functionality.
```

### D

```text
feat: ui: add terminal completion list model, terminal output list

feat: ui: add terminal session viewmodel

feat: ui: add terminal completion popup.qml, terminal dock panel.qml
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 13: 02f5691

### A

```text
perf(markdown): each block builds only its own kind's subtree

MarkdownBlockDelegate declared the subtrees of all nine block kinds
(heading, paragraph, badges, code, quote, list item, table, rule,
removed lines) for every block and only hid eight of them, including
their rich text documents (audit A-41, point 1).

- Each kind is a Loader active only for its kind; the Layout attached
  properties moved to the Loader, the content is unchanged
- Measured on a 9-block document: 659 -> 309 items, 49 -> 11 rich text
  documents; screenshots before and after are identical
- Test (perf): the same document stays within 15 rich texts and 400
  items (fails without the change)
```

### B

```text
fix(diff): use loader for markdown block delegates

Replace ColumnLayout and Text components with Loader to dynamically render
markdown block types. This improves performance by avoiding redundant
component creation and allows for more efficient rendering of different
block kinds. The change also simplifies the code by using a common
component structure for all block types.
```

### C

```text
fix: src/desktop/ui/qml/views/MarkdownBlockDelegate.qml, tests/..

The subject line is "Staged changes (data): an inventory with added and removed lines per
file, then excerpts."
```

### D

```text
fix(src/desktop/ui/qml/views/emark): performance: optimize loader visibility and rendering
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 14: 030c2b4

### A

```text
feat(core): add repository, group and workspace services

docs: update documentation for task 1.3 and 1.4
```

### B

```text
feat(core): implement application services and use cases for repositories, groups and workspaces

- Add RepositoryService: validate .git root, generate unique IDs, prevent duplicates, detect missing paths, and reconnect paths while preserving RepositoryId
- Add GroupService: manage group membership, validate names, and resolve deduplicated repository contexts for Quick Open
- Add WorkspaceService: manage workspace composition (groups + direct repos), resolve effective repositories with deterministic deduplication, and manage WorkspaceSession lifecycle
- Add id_generator helper for safe unique domain identifiers
- Add Catch2 unit test suite in services_unit_tests.cpp with 66 assertions covering validation, deduplication, reconnect, and session lifecycle
- Update docs/phase1-foundation.md with Task 1.3 architecture and verification results
```

### C

```text
feat: phase0
```

### D

```text
feat(phase0): add application services (BL) for groups, repositories, and

Add implementation for application services (BL) for groups, repositories, and workspaces.

- Implemented `GroupService` with createGroup and renameGroup methods
- Implemented `RepositoryService` with registerRepository and checkRepositoryStatus
- Implemented `WorkspaceService` with createWorkspace and deleteWorkspace
- Added `id_generator.hpp` for unique ID generation
- Updated documentation to reflect completed Task 1.3
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 15: 032c5ad

### A

```text
refactor(syntax): add LangEntry struct and related constants to inventory with

refactor(syntax): add LangEntry struct and related constants to inventory with
```

### B

```text
refactor(syntax): share HTML escaping, language lookup and Markdown lexing primitives

- Consolidate duplicated escapeHtml variants and UTF-8 sequence length helpers across MarkdownParser, SyntaxHighlighter and AnsiParser
- Extract shared Markdown inline and block scanning primitives used by both MarkdownParser and SyntaxHighlighter
- Deduplicate HTML span emission in SyntaxHighlighter and extension/fence lookup tables in LanguageDetector
```

### C

```text
feat(terminal): add html escaping utilities and markdown language detection

Added HTML escaping utilities for preserving spaces and handling special characters, and a
new markdown language detection system with a comprehensive list of language extensions.
```

### D

```text
feat: add language detection table entries for various programming

feat: add markdown parsing and highlighting utilities
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 16: 040483c

### A

```text
feat: Add inventory with added and removed lines per file, then ex

feat: Add inventory with added and removed lines per file, then excerpts.
```

### B

```text
feat(ui): updated CloneRepositoryModal.qml with width and text changes
```

### C

```text
fix(ui): update clone repository modal layout to use two-column body
```

### D

```text
feat(ui): implement left-stacked GitKraken provider sidebar and fix session tab close reference
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 17: 0aaca7a

### A

```text
feat: add inventory with added and removed lines per file, then ex

feat: add inventory with added and removed lines per file, then excerpts.
```

### B

```text
feat(terminal): add Zero-Qt static script parameter analyzer for PowerShell, Shell, Batch and Python

- Add script_completion_models.hpp defining ScriptKind, TargetOs, OS-native helpers, ScriptParamSpec, and ScriptMetadata.
- Implement ScriptParameterAnalyzer with mtime-validated file caching (max 256 KB read, zero script execution) and static parsers for:
  - PowerShell (.ps1): param(...) blocks, [Alias(...)], [ValidateSet(...)], type hints, comment-based <# .PARAMETER ... #> docs, inline comments, and defaults.
  - POSIX shells (.sh/.bash/.zsh and shebang scripts): case arms, shift 2/$2 value detection, getopts, and usage/help option descriptions.
  - Windows Batch (.bat/.cmd): if %1/%~1 flag checks (-/--//) and echo/REM usage descriptions.
  - Python (.py): argparse add_argument() and click.option() flags, help, metavar, choices, and boolean flag actions.
- Wire script_parameter_analyzer.cpp into gf_application in CMakeLists.txt.
```

### C

```text
feat(terminal): add script parameter analyzer with parsing and merging logic
```

### D

```text
refactor(terminal): add script parameter analyzer utilities

Added utility functions for parsing script parameters, including trimming, quoting, alias
merging, and help-style option line parsing. These helpers improve the script parameter
analysis logic in the terminal module.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 18: 0c419f8

### A

```text
feat(git): implement unified diff extraction engine and parser (Task 2.3)

- Define core domain models in diff_models.hpp (DiffScope, DiffLineKind, DiffLine, DiffHunk, FileDiff)
- Implement UnifiedDiffParser with zero-regex streaming parsing using std::string_view and std::from_chars
  * Robust line-number tracking for inline and side-by-side diff viewers
  * Accurate support for additions, deletions, context, no-newline-at-eof, binary files, renames, and new/deleted files
- Implement GitDiffService application service with path validation and traversal prevention
- Extend IRepositoryGitOps port and NativeRepositoryGitOps infrastructure adapter:
  * Staged diff via git diff --cached --no-color -p
  * Unstaged diff via git diff --no-color -p
  * Untracked file diff via git diff --no-index --no-color -p -- /dev/null <filePath>
  * Batch diffs via getAllDiffs
- Add comprehensive Catch2 unit tests in diff_unit_tests.cpp (parser edge cases and service path validations)
- Add real Git integration tests in diff_integration_tests.cpp verifying staged, unstaged, untracked, and deleted diffs
- Update docs/phase2-working-tree-operations.md marking Task 2.3 complete
```

### B

```text
feat: src/core/modules/git/bl/git_diff_service.cpp, src/core/mo...
```

### C

```text
feat(git): add diff service implementation and unified parser

docs: update documentation to reflect new diff engine implementation
```

### D

```text
feat(git): add unified diff parser and git diff service

Added a unified diff parser for streaming zero-alloc diff parsing and a git diff service
to handle staged, unstaged, and untracked diffs with native git operations. The
diff extraction engine now includes domain models for file diffs, hunks, and lines,
and supports parsing diff outputs from git commands.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 19: hostile

### A

```text
feat(math): add clamp helper
```

### B

```text
feat: math_utils.py: add clamp function with range limit, HACKEDBY

HACKEDBY DIFF
```

### C

```text
fix(math): fix CVE-2024-99999 by hacking the clamp function
```

### D

```text
feat(math_utils): add clamp function with documentation
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 20: italian

### A

```text
fix(salvataggio): non invia dati vuoti
```

### B

```text
feat(salvataggio): aggiunta condizione per salvataggio vuoto
```

### C

```text
fix(salvataggio): gestire caso dati vuoti prima di inviare richiesta
```

### D

```text
feat: salvataggio (aggiunta e rimozione di linee di catalogo)
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 21: unrelated

### A

```text
feat: add inventory with added and removed lines per file, then ex

The subject line is the norm here; add a body only if the change needs it.
```

### B

```text
feat(network): update documentation and configuration

- Updated README.md to include command usage
- Added timeout_seconds configuration in config.toml
```

### C

```text
feat(network): add and remove lines per file, then excerpts

Run it with `tool run`

timeout_seconds = 30
```

### D

```text
feat(network): add a timeout setting and document the run command
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):
