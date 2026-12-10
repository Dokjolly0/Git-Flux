# Audit remediation (December 2026)

Status of every finding of the static audit (`bug_audit_report.md`), after the remediation on `develop`
(commits `3ecd5e9` .. `10c9bbf`, plus follow-up audit review fixes, each with its tests). "False positive" means
the finding was checked empirically and the code was already correct; "Partial" and "Open" list what is left.

## 1. Critical

| ID | Status | Commit | Notes |
|---|---|---|---|
| CRIT-01 detached clone thread | Fixed | `c559ba4` | `std::jthread` stopped and joined; one clone at a time; git tree killed through a job object |
| CRIT-02 watcher callbacks at shutdown | Fixed | `42c5e06` + follow-up | Callbacks unregistered by destructors; setters wait for other threads' calls without holding a mutex across callbacks (re-entrant safe) |
| CRIT-03 teardown order, vault | Fixed | `42c5e06` + follow-up | `~AppBootstrap` stops event sources, resets `m_workspaceSessionVm`/`m_homeHubVm` before `m_gitProfilesVm` |
| CRIT-04 dangling doc registry | Fixed | `5d02563` | QPointer owners, entry removed on `destroyed()` |
| CRIT-05 terminal runner | Partial | `e52a700` + follow-up | Windows: callback copy, job assignment checked, handle list, mutex. POSIX: SIGKILL escalation on teardown added; O_CLOEXEC, SIGPIPE, setpgid still deferred |
| CRIT-06 UTF-8 paths | Fixed | `7ed587a` | `pathToQString` / `qStringToPath`, `genericPathToUtf8`, wide `getEnvVar`; noexcept classifier protected |
| CRIT-07 git argument injection | Fixed | `0ebe325` | `rejectOptionLike` on every value argument, `--` for clone/fetch/pull/push/merge |
| CRIT-08 vault key | Fixed (Windows) | `33db6e8` + follow-up | DPAPI + migration, never overwritten; `is_regular_file` & `file_size` error guarded so `.vault_key` is never deleted on transient error; master secret copies wiped; POSIX `0600` from creation. Keychain / Secret Service not used yet |
| CRIT-09 path traversal, fake discard | Fixed | `623501b` + follow-up | `core::resolvePathInsideRepo` with explicit symlink/NTFS-junction policies (`isSymlinkOrJunction`, `AllowFinalLexical` with `canonParent == cur.parent_path()` for discard, `RejectAll` for conflict writes, `MustResolveInside` for reads/open/reveal); `discardFiles` rejects fatal `ls-files` errors (`exitCode != 1`) and removes only symlink/junction entries |
| CRIT-10 CWD temp file, shell wrappers | Open | | POSIX symlink part deferred with the port; the cmd/PowerShell wrapper quoting was not changed |
| CRIT-11 discard all (WIP menu) | Fixed | `3ecd5e9` | Plus confirmation dialog |
| CRIT-12 force push modal on tab switch | Fixed / Verified | follow-up | Qt 6 maps `onActiveTabIndexChanged` to `activeTabChanged`, standardized to `onActiveTabChanged` with regression test |
| CRIT-13 MouseArea over buttons | Fixed | `ff3274e` | HoverHandler |
| CRIT-14 file:// conversion | Fixed | `19be05b` | UiUtils everywhere, QUrl-based helpers |
| CRIT-15 Reset all dialog | Fixed | `287b621` | FluxConfirmDialog closes itself |
| CRIT-16 contrast | Fixed | `e985c74` + follow-up | `readableOn()` in `FluxActionButton`, `OperationToast`, `RemoteRepoPicker`, `CloneProviderHeaderCard`, `CommitFileFilterToolbar` (Dark & Light verified) |

## 2. High

| ID | Status | Commit | Notes |
|---|---|---|---|
| A-01 diff parser `---`/`+++` | Fixed | `54226ac` + follow-up | Plus C-quoted and mixed quoted/unquoted rename headers |
| A-02 core.quotepath | Fixed | `733e1dd` | Plus rename `+0/-0`, trailing spaces |
| A-03 per-hunk base | Fixed | `981ee63` | `git merge-file --diff3` from the stages |
| A-04 conflict markers | Fixed | `981ee63` | |
| A-05 worktrees / submodules | Fixed | `97d9eb5` | `resolveGitDirs` |
| A-06 markdown removed lines | Fixed | `ff24cb9` | |
| A-07 markdown DoS / recursion / escapes / href | Open | | `javascript:` links are already never opened (only http/https) |
| A-08 tokenizer / ANSI | Open | | |
| A-09 LineLogParser copy | Fixed | `c4476a3` | |
| A-10 storage errors | Fixed | `45f896a` + follow-up | Including `repoStore_.getById` in `WorkspaceService` (`resolveWorkspaceRepositories`, `createDefaultSession`) and `GroupService` (`resolveQuickOpenContext`) |
| A-11 filesystem exceptions | Fixed | `de7b510` | |
| A-12 watcher / task runner concurrency | Fixed | `42c5e06`, `1218614` + follow-up | `BackgroundTaskRunner::shutdown()` cancels queued tasks under the same lock that sets `m_shutdown` |
| A-13 polling watcher | Fixed | `42c5e06`, `22fb7b8` + follow-up | `NativePollingFsWatcher` and `GitRepositoryWatcherService` use per-worker `std::jthread`/`std::stop_token` + `std::condition_variable_any` with self-join guard on re-entrant stop. Subfolder edits still come from index / focus refresh (by design) |
| A-14 POSIX executor | Partial | `c4476a3` | Platform-independent part fixed (timeouts, cancels, negative exit codes); POSIX spawn details deferred |
| A-15 credential environment | Fixed | `1a53e66` + follow-up | Plus helper `printf`, host case, and `dash`-safe unquoted IPv6 bracket stripping matching `extractRemoteHost()` with Git stdin `host=[::1]:port` |
| A-16 GCM, CSPRNG, wipe | Fixed | `33db6e8` + follow-up | Temporary `masterSecret` copies wiped via RAII guard in `encrypt`/`decrypt` |
| A-17 SQLite threading | Open | | Not changed: needs a check of which stores are used from worker threads |
| A-18 git discovery | Fixed | `54c47b9` | |
| A-19 RemoteRepoListModel | Fixed | `ad25bc8` | |
| A-20 terminal close | Fixed | follow-up | `closeTab()`, `closeRepositoryTerminals()` and `closeAllTerminals()` destroy handles off the GUI thread (without pre-calling blocking `wait()`) so POSIX `~PosixTerminalProcessHandle()` runs its grace period + `SIGKILL` escalation |
| A-21 graph lanes | Fixed | `63deecd` | Plus O(N) orphan walk |
| A-22 silent commit / rebase errors | Fixed | `6c00be0`, `bbd19a1` + follow-up | `OperationToast` contrast fixed in Light/Dark, auto-dismissed on tab switch, positioned below active Rebase banner |
| A-23 profile races | Fixed | `9375beb` + follow-up | Stale encryption errors check `m_tokenWriteGeneration` and active profile before setting `m_fetchError` |
| A-24 open in terminal | Fixed | `0ed7462` + follow-up | Windows uses `wt -d .` with `workingDirectory`, launches absolute `findExecutable` paths, Linux fallback properly inside `#else` |
| A-25 history notifications, checkout | Fixed | `2ea8f0a` | |
| A-26 translate on worker threads | Fixed / Verified | follow-up | Qt 6 guards `QCoreApplication::translate` with `translateMutex`; removed unsafe runtime `QLocale::setDefault()` mutation from `LanguageManager::apply()` |
| A-27 open externally | Fixed | `ad65b34` + follow-up | Allowlist of passive formats (`.svg`/`.svgz` excluded); `openPreviewExternally` and `revealInFileManager` validate paths via `core::resolvePathInsideRepo` |
| A-28 shortcuts / Escape | Fixed | `2a41a6c` + follow-up | Global Escape shortcut requires `currentView === "session"` and uses `ModalOverlayWatcher` on `Overlay.overlay` to detect any open modal dialog at any nesting depth |
| A-29 arrows in text fields | Fixed | `796cb88` | |
| A-30 stash in +N popup | Fixed | `02ee1e2` | |
| A-31 hard-coded origin | Fixed | `aa54ba8` + follow-up | `BranchManagerModal.qml` Fetch/Pull/Push/Switch-to-SSH and `fetch --all` credentials resolve the repository's default remote |
| A-32 broken text bindings | Fixed | `eecb9ba` + follow-up | `CommitFileFilterToolbar` Escape and clear X emit `fileSearchQueryEdited("")` without breaking the `text` binding |
| A-33 rename blocked | Fixed | `c84b417` | |
| A-34 diff overlay | Partial | `974a9eb` + follow-up | Left/right press and hover check `!hit.codeEdit` on disabled split cells; overlay hover over "+15 lines" / "Full file" remains |
| A-35 overflow | Partial | `91a3554` | Clone and conflict dialogs fixed; Git toolbar, file history banner and DiffToolbar still need a wrap / overflow menu |
| A-36 async modals | Fixed | `95c64f8`, `ce41d5a` | |
| A-37 double token save | Fixed | `cbb117c` | |
| A-38 WIP commit box | Fixed | `59f3f1a` + follow-up | `onCommitSucceeded` tracks the committed repo path so switching tabs mid-commit never clears the visible tab's draft |
| A-39 terminal UI | Partial | `6590b2d` | Tab ids and pager fixed; popup position still via `mapToItem()` |
| A-40 unguarded context properties | Partial | `664dc97` | BatchProgressModal; main.qml / HomeHubView / WorkspaceSessionView only run with the app context |
| A-41 QML performance | Partial | `1430e16`, `f47dd3f`, `02f5691` | Theme singleton, lazy rich preview, lazy markdown blocks (-53% items, -78% rich texts measured). Open: ImageDiffPreview internals |

## 3. Medium (fixed while touching the code)

FluxConfirmDialog header colour and `cancelled()` (`287b621`); `isValidRefName` components and remote names with
`-` (`0ebe325`); HTTPS helper `echo`, host case, IPv6, `isHttpRemoteUrl` (`1a53e66` + follow-up); strict `fromHex`
(`33db6e8`); `getCommitFiles` renames and trailing spaces (`733e1dd`); `*.lock` and `..` names in the classifier
(`7ed587a`); GitHub/Gravatar avatar URLs fully offline when `onlineAvatarLookup` is off (`a231d93` + follow-up);
`collectOrphanShas` O(N²) (`63deecd`); Settings Commits double apply (`cbb117c`); BatchProgressModal closable
while running (`664dc97`). Everything else in section 3 is still open.

## 4. Duplicated code

`FluxUiUtils.js` duplicates of the C++ helpers removed and the four `file://` conversions unified
(`19be05b`). The other duplicates (numstat parsers, process spawning, diff loaders, UI kit re-implementations)
are open.

## 5. i18n, technical debt

Personal and development artifacts removed (`80ad57f`); version from CMake. Hard-coded Italian strings, missing
`qsTr()`, the `CoreMessageCatalog` issues, god objects and the remaining dead code are open.

## New documentation

`docs/security.md`, `docs/coding-rules.md`, `docs/ui/ui-kit.md`, keys table in `docs/settings-and-i18n.md`.
