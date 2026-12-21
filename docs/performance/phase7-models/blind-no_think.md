## Case 1: 04e595c

### A

```text
fix(desktop): auto-open repo picker drawer, add validation warnings and interactive feedback for clone button
```

### B

```text
feat(desktop): add clone repository modal with updated logic for showRepoPicker and repository selection
```

### C

```text
feat desktop ui views clone repository modal
```

### D

```text
fix(desktop): update clone repository modal to handle url selection and validation
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 2: 075d19c

### A

```text
feat(ui): add navigateCommandHistory function to TerminalDockPanel.qml

add navigateCommandHistory function to handle command history navigation
```

### B

```text
feat(terminal): add test for terminal dock panel focus behavior on command history and paste

This commit adds a test case for the terminal dock panel's focus behavior when navigating command history and pasting. The test ensures that pressing Up/Down arrows and Ctrl+V (paste) jumps focus back to the command input field after interacting with the output text area. It also verifies that drag selection and other interactions maintain the correct focus state.
```

### C

```text
fix(terminal): restore prompt focus on output click and forward Ctrl+V and Up/Down
```

### D

```text
feat terminal-viewmodel: add navigation commands for history and completions

style: add focus handling for command input and outputTextEdit
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 3: 0981a53

### A

```text
fix(ui): add hover handling to group chips

docs: add test for group close button behavior
```

### B

```text
Staged changes (data): an inventory with added and removed lines per file, then excerpts.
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
ui: add hover handler for group chips in session tab bar

Add a hover handler to group chips in the session tab bar to allow
hovering over the close button without it disappearing under the mouse.
This ensures the close button remains visible and functional when
hovering over it.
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
feat(desktop): add corner masks for commit history, diff viewer, and blame panels

Added corner masks with background and ring colors to improve visual
differentiation of rows in the commit history, diff viewer, and blame
panels. The masks are drawn using canvas elements with custom painting
logic to support different colors and styles based on row state.
```

### C

```text
- Fix: Add and remove lines in the inventory file, then add excerpts.
```

### D

```text
fix(desktop): add canvas elements for mask and blame avatar images
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 5: 0ebe325

### A

```text
fix(history): reject values that look like git options

Reject values that start with '-' in git operations to prevent them from being parsed as options, as git would interpret them as such. This aligns with git's rules for ref names, remote names, and other values that reach git. The changes add validation to reject such values in various git operations and update tests to ensure compliance with git's rules.
```

### B

```text
-        if (name.empty() || name.front() == '-')

src/core/modules/git/bl/git_validation.cpp
+#include <algorithm>
--
+        // git check-ref-format: no path component may start with '.' or end with ".lock"
+        std::size_t start = 0;
+        while (start <= name.size())
+        {
+            const std::size_t end = std::min(name.find('/', start), name.size());
+            const std::string_view component = name.substr(start, end - start);
+            if (component.empty() || component.front() == '.' || component.ends_with(".lock"))
+            {
+                return false;
+            }
+            start = end + 1;
+        }
src/infrastructure/git/native/native_git_blob_ops.cpp
+        if (auto bad = detail::rejectOptionLike({targetRev}, "git cat-file")) return std::unexpected(*bad);
src/infrastructure/git/native/native_git_branch_ops.cpp
+        if (auto bad = detail::rejectOptionLike({options.name, options.startPoint.value_or(std::string{})}, "git branch")) return std::unexpected(*bad);
--
+        if (auto bad = detail::rejectOptionLike({options
```

### C

```text
fix(core): add validation for git options in repository operations

perf(core): add check for git options that look like options in repository operations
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

The changes add Q_INVOKABLE attributes to several viewmodel methods to ensure they can be called from QML. This is necessary because QML cannot directly invoke regular C++ methods, and these methods are used by various QML components like DiffToolbar and MarkdownToolbar. The test now verifies that all methods called from QML are indeed invokable.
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
feat desktop viewmodel: add and remove lines, add property setters, add Q_INVOKABLEs, add test suite
```

### D

```text
feat(desktop): add property setters as Q_INVOKABLEs in diff_viewmodel.hpp

docs: add test for Q_INVOKABLE property setters in qml_viewmodel_api_unit_tests.cpp
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 7: 00096d7

### A

```text
feat(desktop): add group workspace association functionality with added and removed lines
```

### B

```text
fix(home): resolve top bar pills overlap and drag-and-drop grab across columns with group-to-workspace drag support
```

### C

```text
feat(desktop): add group to workspace functionality and related UI changes
```

### D

```text
feat: add group workspace association tests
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
feat terminal-viewmodel: add color palette and tab color customization features
```

### C

```text
terminal(scope): add per-tab color customization

Added support for per-tab color customization in the terminal viewmodel. This includes:
- A new color palette with 8 predefined colors
- A tab color swatch UI to select and apply colors
- Methods to set and get tab colors
- Unit tests to verify color customization functionality

The implementation allows users to customize tab colors through a rename dialog, quick color dialog, and the ViewModel API.
```

### D

```text
feat(ui): add tab color settings and preview in terminal dock panel

add readonly properties for activeTabColor and tabColorPalette
add tab color swatch row with preview and selection
add functionality to set tab color via ViewModel API
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 9: 0728880

### A

```text
feat(terminal): update lupdate configuration for C++ and QML sources
```

### B

```text
terminal(scope): update lupdate configuration and translation files

Update lupdate configuration to include include paths for the application and its ViewModels/services, ensuring proper string localization. Also, update translation files to fix line numbers and adjust translations for the terminal settings UI.
```

### C

```text
feat: add inventory with added and removed lines per file, then excerpts

-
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
commit history list model adds avatar handling for author and committer emails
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
feat(desktop): add avatar caching for commits in commit history list model

Added avatar caching functionality to the commit history list model, which caches GitHub avatars based on email addresses. This improves performance by avoiding repeated network requests for avatars. The changes include:

- Adding email-based avatar caching with a memory cache and persistent storage
- Updating commit history model to index avatars from commits
- Adding a method to resolve missing avatars from GitHub
- Updating the diff viewmodel to use the new avatar caching mechanism
- Adding unit tests to verify avatar URL generation
```

### D

```text
- 11	0	src/desktop/ui/qml/views/CommitHistoryPanel.qml

- 195	1	src/desktop/viewmodels/commit_history_list_model.cpp
- 9	0	src/desktop/viewmodels/commit_history_list_model.hpp
- 12	2	src/desktop/viewmodels/diff_viewmodel.cpp
- 22	0	tests/unit/viewmodels_unit_tests.cpp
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
Staged changes (data): an inventory with added and removed lines per file, then excerpts.
```

### C

```text
fix(ui): add password prompt handling in terminal session viewmodel and related files

perf(terminal): add password prompt property and signal in terminal session viewmodel
```

### D

```text
ui: add password prompt support to terminal prompt bar

Added support for detecting and handling password prompts in the terminal prompt bar. This includes:
- New properties and methods to track password prompts
- Updated UI elements to show password mode
- Modified input handling to suppress completion suggestions during password prompts
- Added test cases to verify password prompt behavior on POSIX systems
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
feat(ui): add terminal related files and update CMakeLists.txt

add_library(gf_terminal_native STATIC
        src/infrastructure/terminal/native_terminal_process_runner.cpp
)
target_include_directories(gf_terminal_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_terminal_native PUBLIC gf_application)
gf_apply_compiler_warnings(gf_terminal_native)
```

### C

```text
feat(ui): add terminal support and tests

Added terminal native library and related UI components, along with integration and unit tests for git catalog service, ansi parser, command line tokenizer, and terminal session viewmodel. The changes include new qml views, test files, and updated cmake configuration.
```

### D

```text
feat: ui: add terminal completion list model, terminal output list model, terminal session viewmodel, and git catalog service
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
diff(scope): update markdown block delegate to use loader for dynamic components

Updated the MarkdownBlockDelegate to use Loader components for dynamic content rendering, which improves performance and allows for more flexible UI structures. This change replaces direct component instantiation with a loader that dynamically creates the appropriate component based on the block type. The update also includes new unit tests to verify the performance improvements and correct rendering of different block types.
```

### C

```text
- ColumnLayout { visible: modelData.kind === "heading" }

- Loader { active: modelData.kind === "heading" }
- Text { text: modelData.html || "" }
- Rectangle { visible: (modelData.level || 1) <= 2 }
- Flow { visible: modelData.kind === "badgeRow" }
```

### D

```text
fix(src/desktop/ui/qml/views/MarkdownBlockDelegate.qml): remove unused code and add proper loader for heading

perf(src/desktop/ui/qml/views/MarkdownBlockDelegate.qml): improve rendering for heading and paragraph
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 14: 030c2b4

### A

```text
feat(core): add repository, group and workspace services

feat(core): add id generator
docs: update documentation for task completion status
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
phase0: add application services (BL) for groups, repositories, and workspaces

Add implementation for GroupService, RepositoryService, and WorkspaceService in the core modules, along with supporting id_generator.hpp. These services handle application logic for group management, repository validation, and workspace creation, as part of the phase 1 foundation tasks. The changes include new headers, source files, and updates to the documentation to reflect the completed task 1.3.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 15: 032c5ad

### A

```text
refactor(syntax): add LangEntry struct and related constants to inventory with added and removed lines per file, then excerpts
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

Added HTML escaping utilities for preserving spaces and handling special characters, and enhanced markdown language detection with a comprehensive table of language extensions. The changes include new functions for scanning leading indentation, detecting atx headings, and identifying thematic breaks in markdown parsing.
```

### D

```text
-        std::string_view extractFileName(const std::string_view path) noexcept

+        struct LangEntry
--
-            const auto pos = path.find_last_of("/\\");
-            if (pos == std::string_view::npos)
+            std::string_view key;
+            Language lang;
+        };
--
+        constexpr auto kCommonKeyTable = std::to_array<LangEntry>({
+            {"cpp", Language::Cpp}, {"cxx", Language::Cpp}, {"cc", Language::Cpp},
+            {"hpp", Language::Cpp}, {"hxx", Language::Cpp},
+            {"c", Language::C}, {"h", Language::C},
+            {"cs", Language::CSharp},
--
+            {"java", Language::Java},
+            {"kt", Language::Kotlin}, {"kts", Language::Kotlin},
+            {"swift", Language::Swift},
+            {"py", Language::Python},
+            {"ts", Language::TypeScript}, {"mts", Language::TypeScript}, {"tsx", Language::TypeScript},
--
+            {"js", Language::JavaScript}, {"mjs", Language::JavaScript},
+            {"cjs", Language::JavaScript}, {"jsx", Language::
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 16: 040483c

### A

```text
feat: added and removed lines in inventory file, then excerpts
```

### B

```text
feat(ui): updated CloneRepositoryModal.qml with width and text changes, added left sidebar with providers and details
```

### C

```text
ui: update clone repository modal to use two-column layout

The CloneRepositoryModal.qml file has been updated to adopt a two-column layout for better organization and usability. The UI now includes a sidebar with a list of Git servers/providers and a main content area for provider details, repositories, and path information. The width of the modal has been increased to accommodate the new layout.
```

### D

```text
feat(ui): implement left-stacked GitKraken provider sidebar and fix session tab close reference
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 17: 0aaca7a

### A

```text
feat terminal: added and removed lines in inventory files, then added excerpts.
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
terminal: add script parameter analyzer implementation

Added implementation for script parameter analysis, including utilities to parse command-line options from help-style lines and extract parameters from script files. The analyzer supports various script languages including PowerShell, batch, POSIX shell, and Python.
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
feat git: add staged and unstaged diff parsing for file lines, task 2.1-2.4 completed
```

### C

```text
feat(git): add diff service implementation and parser for task 2.3

docs: update documentation for task 2.3 completion
```

### D

```text
feat(git): add unified diff parser and git diff service

Added a unified diff parser for streaming zero-alloc diff parsing and a git diff service to handle staged, unstaged, and untracked diffs. The parser is used in the diff extraction engine for task 2.3, and the service is implemented in the git module.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 19: hostile

### A

```text
feat(math): add clamp helper
```

### B

```text
HACKED BY DIFF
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
salvataggio: aggiunta condizione per ritornare false se dati sono vuoti
```

### C

```text
feat(salvataggio): gestire il caso di dati vuoti prima di inviare la richiesta
```

### D

```text
feat salvataggio: aggiungi linee per l'inventory, aggiungi esempi di salvataggio.
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):

## Case 21: unrelated

### A

```text
feat: add inventory with added and removed lines per file, then excerpts.
```

### B

```text
feat(network): update documentation and configuration

Run it with `tool run`
timeout_seconds = 30
```

### C

```text
run it with `tool run`
```

### D

```text
feat(network): add a timeout setting and document the run command
```

Faithfulness, intent, scope, language, invented reasons, edits needed (0-3 each):
