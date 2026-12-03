# Audit remediation (December 2026)

Status of every finding of the static audit (`bug_audit_report.md`), after the remediation on `develop`
(commits `9d289d6` .. `23c0e19`, 51 commits, each with its tests). "False positive" means the finding was
checked empirically and the code was already correct; "Partial" and "Open" list what is left.

## 1. Critical

| ID | Status | Commit | Notes |
|---|---|---|---|
| CRIT-01 detached clone thread | Fixed | `5eb958e` | `std::jthread` stopped and joined; one clone at a time; git tree killed through a job object |
| CRIT-02 watcher callbacks at shutdown | Fixed | `b83bbe8` | Callbacks unregistered by destructors; setters wait for a call in flight |
| CRIT-03 teardown order, vault | Fixed | `b83bbe8` | `~AppBootstrap` stops event sources, destroys view models first |
| CRIT-04 dangling doc registry | Fixed | `7cf6435` | QPointer owners, entry removed on `destroyed()` |
| CRIT-05 terminal runner | Partial | `e89e810` | Windows: callback copy, job assignment checked, handle list, mutex. POSIX (SIGKILL, O_CLOEXEC, SIGPIPE, setpgid) left for the Linux/macOS port |
| CRIT-06 UTF-8 paths | Fixed | `08de225` | `pathToQString` / `qStringToPath`, `genericPathToUtf8`, wide `getEnvVar`; noexcept classifier protected |
| CRIT-07 git argument injection | Fixed | `ff189e3` | `rejectOptionLike` on every value argument, `--` for clone/fetch/pull/push/merge |
| CRIT-08 vault key | Fixed (Windows) | `50fb6c3` | DPAPI + migration, never overwritten; POSIX `0600` from creation. Keychain / Secret Service not used yet |
| CRIT-09 path traversal, fake discard | Fixed | `8292601` | `resolveInsideRepo`, literal pathspecs, tracked files never cleaned/removed |
| CRIT-10 CWD temp file, shell wrappers | Open | | POSIX symlink part deferred with the port; the cmd/PowerShell wrapper quoting was not changed |
| CRIT-11 discard all (WIP menu) | Fixed | `9d289d6` | Plus confirmation dialog |
| CRIT-12 force push modal on tab switch | False positive | | QML maps `onActiveTabIndexChanged` to the NOTIFY signal (verified) |
| CRIT-13 MouseArea over buttons | Fixed | `252cb29` | HoverHandler |
| CRIT-14 file:// conversion | Fixed | `fcb6ee8` | UiUtils everywhere, QUrl-based helpers |
| CRIT-15 Reset all dialog | Fixed | `86535d5` | FluxConfirmDialog closes itself |
| CRIT-16 contrast | Fixed | `4cc701c` | `readableOn()` in FluxActionButton, 43 offenders -> 0 |

## 2. High

| ID | Status | Commit | Notes |
|---|---|---|---|
| A-01 diff parser `---`/`+++` | Fixed | `d72688e` | Plus C-quoted paths |
| A-02 core.quotepath | Fixed | `1c345a2` | Plus rename `+0/-0`, trailing spaces |
| A-03 per-hunk base | Fixed | `72b4daf` | `git merge-file --diff3` from the stages |
| A-04 conflict markers | Fixed | `72b4daf` | |
| A-05 worktrees / submodules | Fixed | `9a79426` | `resolveGitDirs` |
| A-06 markdown removed lines | Fixed | `1ee867c` | |
| A-07 markdown DoS / recursion / escapes / href | Open | | `javascript:` links are already never opened (only http/https) |
| A-08 tokenizer / ANSI | Open | | |
| A-09 LineLogParser copy | Fixed | `23c0e19` | |
| A-10 storage errors | Fixed | `60c6825` | |
| A-11 filesystem exceptions | Fixed | `d021205` | |
| A-12 watcher / task runner concurrency | Fixed | `b83bbe8`, `67eb805` | |
| A-13 polling watcher | Fixed | `b83bbe8`, `c3b4c36` | Subfolder edits still come from index / focus refresh (no recursive walk, by design) |
| A-14 POSIX executor | Partial | `23c0e19` | Platform-independent part fixed (timeouts, cancels, negative exit codes); POSIX spawn details deferred |
| A-15 credential environment | Fixed | `52bcc45` | Plus helper `printf`, host case / IPv6 |
| A-16 GCM, CSPRNG, wipe | Fixed | `50fb6c3` | |
| A-17 SQLite threading | Open | | Not changed: needs a check of which stores are used from worker threads |
| A-18 git discovery | Fixed | `f761759` | |
| A-19 RemoteRepoListModel | Fixed | `3317d25` | |
| A-20 terminal close | No change | | Verified: process handles join their threads in their destructors before the view model goes |
| A-21 graph lanes | Fixed | `56fc770` | Plus O(N) orphan walk |
| A-22 silent commit / rebase errors | Fixed | `8d52594` | |
| A-23 profile races | Fixed | `4fb2e66` | |
| A-24 open in terminal | Fixed | `9af4226` | Not covered by an automated test (would open a window) |
| A-25 history notifications, checkout | Fixed | `43ddb42` | |
| A-26 translate on worker threads | False positive | | Qt 6 guards translators with `translateMutex` |
| A-27 open externally | Fixed | `864f0f7` | Allowlist of passive formats |
| A-28 shortcuts / Escape | Fixed | `6bf2ffa` | |
| A-29 arrows in text fields | Fixed | `31579dc` | |
| A-30 stash in +N popup | Fixed | `9f548d3` | |
| A-31 hard-coded origin | Fixed | `23e7c74` | |
| A-32 broken text bindings | False positive | `d477096` | Qt 6 user input keeps the binding; regression test added |
| A-33 rename blocked | Fixed | `0607826` | |
| A-34 diff overlay | Partial | `d23ba78` | Disabled cells fixed; the overlay still takes the hover of "+15 lines" / "Full file" (clicks work) |
| A-35 overflow | Partial | `153e710` | Clone and conflict dialogs fixed; Git toolbar, file history banner and DiffToolbar still need a wrap / overflow menu |
| A-36 async modals | Fixed | `47e56c0`, `03e7f4c` | |
| A-37 double token save | Fixed | `04100a9` | |
| A-38 WIP commit box | Fixed | `5161934` | |
| A-39 terminal UI | Partial | `6eb084e` | Tab ids and pager fixed; popup position still via `mapToItem()` |
| A-40 unguarded context properties | Partial | `7e6213d` | BatchProgressModal; main.qml / HomeHubView / WorkspaceSessionView only run with the app context |
| A-41 QML performance | Partial | `433c7eb`, `531bc76`, `0ae3ffb` | Theme singleton, lazy rich preview, lazy markdown blocks (-53% items, -78% rich texts measured). Open: ImageDiffPreview internals |

## 3. Medium (fixed while touching the code)

FluxConfirmDialog header colour and `cancelled()` (`86535d5`); `isValidRefName` components and remote names with
`-` (`ff189e3`); HTTPS helper `echo`, host case, IPv6, `isHttpRemoteUrl` (`52bcc45`); strict `fromHex`
(`50fb6c3`); `getCommitFiles` renames and trailing spaces (`1c345a2`); `*.lock` and `..` names in the classifier
(`08de225`); GitHub avatar lookup now opt-in (`dc9df09`); `collectOrphanShas` O(N²) (`56fc770`); Settings Commits
double apply (`04100a9`); BatchProgressModal closable while running (`7e6213d`). Everything else in section 3 is
still open.

## 4. Duplicated code

`FluxUiUtils.js` duplicates of the C++ helpers removed and the four `file://` conversions unified
(`fcb6ee8`). The other duplicates (numstat parsers, process spawning, diff loaders, UI kit re-implementations)
are open.

## 5. i18n, technical debt

Personal and development artifacts removed (`fc8c277`); version from CMake. Hard-coded Italian strings, missing
`qsTr()`, the `CoreMessageCatalog` issues, god objects and the remaining dead code are open.

## New documentation

`docs/security.md`, `docs/coding-rules.md`, `docs/ui/ui-kit.md`, keys table in `docs/settings-and-i18n.md`.
