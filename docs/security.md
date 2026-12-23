# Security rules

GitFlux works on repositories that may come from anyone: file names, file contents, branch and remote names
and URLs from provider APIs are untrusted input. These rules keep that input from running code or touching
files outside the repository. Each rule names the code that enforces it and its test.

## Opening files with the system application

"Open" / "Before" / "After" in the rich preview hand a file to the shell (`QDesktopServices::openUrl`,
`ShellExecute` on Windows). For an executable or a script that means running it.

- Only passive document formats are opened: raster images, PDF, text and Markdown, modern Office and OpenDocument
  files (no macro-enabled or legacy formats), audio, video, fonts and browsable archives
  (`src/desktop/services/external_open_policy.hpp`, an allowlist). Everything else — including unknown extensions,
  `.exe`, `.bat`, `.ps1`, `.vbs`, `.js`, `.lnk`, `.jar`, `.html`, `.svg`/`.svgz` (browsers execute embedded scripts),
  and `.docm` — is refused.
- `DiffViewModel.canOpenExternally` hides the buttons for refused files; `openPreviewExternally` and
  `revealInFileManager` also validate the working-tree path with `core::resolvePathInsideRepo`.
- Older revisions are extracted to `%TEMP%/git-flux-preview/<random>/`, created exclusively; folders older than a
  day are removed the first time a preview is extracted.
- Test: `tests/unit/diff_preview_unit_tests.cpp` ("Only passive document formats...").

## Finding the git executable

- `GitDiscovery::findInPath` walks `PATH` itself and accepts only absolute directories and regular files. It
  replaced `SearchPathW(nullptr, ...)`, which looks in the current directory first: with a repository as the
  current directory, a `git.exe` committed into it would have been run (CWE-427). Relative and empty `PATH`
  entries, which also resolve against the current directory, are skipped; a directory named `git` is not taken
  for the executable on POSIX.
- Test: `tests/unit/core_git_unit_tests.cpp` ("GitDiscovery searches only absolute PATH entries...").

## Arguments passed to git

Branch, tag and remote names, URLs and revisions reach git as command-line arguments. A value starting with `-`
would be parsed as an option: `--upload-pack=<cmd>` as a URL or remote runs a command, `--output=<file>` as a
revision makes `git diff`/`git show` write a file.

- Every `NativeRepositoryGitOps` operation that receives such a value calls `detail::rejectOptionLike(...)`
  (`src/infrastructure/git/native/native_git_ops_internal.hpp`) before running git and fails with
  `InvalidOperation`. The only option accepted as a value is `--all` as a `git log` range.
- `clone`, `fetch`, `pull`, `push` and `merge` also put `--` before their positional arguments.
- File paths always follow `--` (they may legitimately start with `-`).
- Validation in the services matches git's rules: `isValidRefName` follows `git check-ref-format` (no
  component starting with `.` or ending in `.lock`, no leading `-`), `isValidRemoteName` refuses a leading `-`.
- Tests: `tests/integration/remote_merge_integration_tests.cpp` ("Git operations refuse values that git would read
  as options") and `tests/unit/core_git_unit_tests.cpp` ("Ref and remote names follow git check-ref-format").

## File paths from the UI and from git output

- Every direct file access with a repository-relative path (discard fallback, conflict file read and write,
  working-tree blob read, untracked diff with `--no-index`, external preview open, reveal in file manager) goes
  through `core::resolvePathInsideRepo` (`src/core/shared/repo_path_safety.hpp`, wrapped by
  `detail::resolveInsideRepo`): absolute or rooted paths, NUL bytes and `..` components are refused, and every
  component is inspected with `symlink_status` + `isSymlinkOrJunction` (catching both symlinks and Windows NTFS
  directory junctions created via `mklink /J`):
  - `RejectAll` (conflict resolution writes): rejects any symlink or junction, including dangling links pointing
    outside the repo.
  - `AllowFinalLexical` (`discardFiles`): rejects intermediate symlinked/junctioned directories (also verifying
    `canonParent == cur.parent_path()`) and returns the lexical link path so discarding an untracked symlink or
    NTFS junction pointing to a tracked directory removes only the link/junction, never its target.
  - `MustResolveInside` (reads, open externally, reveal): follows symlink/junction chains explicitly (failing on
    inspection errors and dangling targets outside the repo) and requires the resolved path to remain inside the
    repository.
- The services validate the same paths first (`validateRelativeFilePath`), including `GitConflictService`.
- `discardFiles` uses literal pathspecs (a file named `*.txt` is not a pattern). When `git restore` fails on a
  tracked file (for example because of `index.lock`) or when `git ls-files` fails with a fatal error (`exitCode != 1`,
  timeout, cancellation), the error is returned without falling through: `git clean` and direct removal run only
  for confirmed untracked content (`ls-files` exit code `1`), using `symlink_status` + `remove` for symlinks.
- Partial staging, unstaging and discarding (`applyPartialStaging`) validates relative paths in `GitStagingService`,
  reads tracked diffs with `--literal-pathspecs`, enforces `MustResolveInside` before `git diff --no-index` on
  untracked files and `RejectAll` before `git apply --reverse` writes to the working tree, and streams the patch over
  `stdin` with no temporary files.
- Tests: `tests/integration/staging_integration_tests.cpp` ("Discard and conflict writes never fake success nor
  leave the repository", "Partial (hunk and single-line) staging, unstaging and discarding with real Git").

## Saved provider tokens (`CryptoVault`)

Tokens are stored in SQLite encrypted with AES-256-GCM; the key is derived (PBKDF2-HMAC-SHA256, Argon2id
accepted on decryption) from a per-user master secret kept in `~/.local/share/GitFlux/.vault_key`.

- Windows: the master secret is encrypted with DPAPI for the current user (`dpapi:<hex>` in the file); a key file
  written in clear by an older version is protected in place on first use. Other platforms: the file is created
  with mode `0600` from the first byte (`O_EXCL`), no window where it is readable by others. (macOS Keychain and
  Linux Secret Service are not used yet.)
- The key file is never truncated or regenerated when it exists as a non-regular entry or cannot be inspected,
  read, or parsed (`is_regular_file` and `file_size` errors, antivirus lock, corruption, another user): encryption
  and decryption fail with an error instead, so saved tokens are not lost. A new key is created exclusively; if
  another instance created one meanwhile, that one is used. An empty regular file (a creation that never completed)
  is replaced.
- Decryption requires the exact sizes (salt 16, IV 12, tag 16 bytes): OpenSSL alone accepts GCM tags down to 4
  bytes. Hex parsing is strict. Random bytes come only from OpenSSL (`RAND_bytes`); there is no fallback to
  `std::random_device`.
- Derived keys, decrypted buffers, and temporary master-secret copies returned by `getOrCreateMasterSecret()` are
  wiped with `OPENSSL_cleanse`; the cached master secret is wiped when the vault is destroyed.
- Tests: `tests/unit/crypto_and_profiles_unit_tests.cpp` (key persistence, legacy migration, corrupted file kept,
  truncated GCM components, strict hex).

## Requests to AI providers

GitFlux sends repository content to an AI provider only through `ai::bl::CommitMessageGenerator` (tasks 7.3 and
7.4b of [Phase 7](phase7-ai-assisted-commit-review-workflows.md)). The provider kind (OpenAI compatible, OpenAI
Responses, Gemini, Anthropic Messages) changes only the envelope, built by `ai::bl::ProviderProtocol`.

- **Destination.** `EndpointPolicy` accepts `https://` anywhere and `http://` only on explicit loopback hosts
  (`localhost`, `127.0.0.0/8`, `[::1]`; `127.0.0.1.evil.com` and `localhost.evil.com` are not loopback). URLs with
  user info, query, fragment, `.`/`..` segments, spaces, controls or backslashes are refused.
- **Consent.** `prepare()` builds the exact body and an approval key over provider kind, URL, model and body; the dialog shows that
  text, its size, the URL and whether the API key goes with it. `generate()` runs every check again at send time
  (AI on, repository in *Send with confirmation*, endpoint, secret check) and sends only if the key matches: a new
  note, language, model, URL, staging or selection needs a new confirmation. *Local only* refuses even a loopback
  endpoint. The focus of the confirmation starts on *Back*.
- **Send without confirmation (task 7.7).** An explicit repository mode, never the default, approved in Settings for
  one destination: provider kind, URL and model (`ai.unconfirmed_destination`). Only then the preview skips the
  confirmation step; the pack, exclusions, token limit and the approval key check at send time are unchanged.
  Another destination, or any secret finding in the content (even accepted with *Send anyway*), shows the
  confirmation again. The text sent stays readable in the dialog. Leaving the mode everywhere forgets the destination.
- **Check the draft (task 7b.1).** The same path, consent and checks, with one more input: the commit message
  typed by the user, inside `<draft>` in the approved text. Editing the draft voids a pending confirmation, and the
  approval of one action never covers the other (a review cannot be resent as a message request, or the reverse).
- **Explain selection (task 7b.2).** A second instance of the preview reads only what the user chose: a commit
  against one of its parents, or one block of a diff (staged, not staged, or of a commit). Commit and parent are
  object ids, hexadecimal only, so they are never read as an option or a range, and the parent must be one of the
  commit's own (`rev-list --parents`). A block is read through literal pathspecs (`:(literal)`, the file and its
  old name) and only its changed lines inside the block's `@@` ranges are kept. The working tree is read only for a
  block the user chose, never whole. No note, staging or commit message goes with an explanation; the same consent
  and checks apply, and its approval covers nothing else.
- **Summarize before push (task 7b.3).** The same instance reads the commits of a local branch after a base, and
  their subjects (never their bodies). The range is resolved from local refs only (`for-each-ref`, `merge-base`,
  `rev-list`, `log`): GitFlux never fetches or pushes for it, and says when the upstream has no local copy or is
  not set. The bases offered are the upstream's local copy, the remote's default branch and the local `main` or
  `master`; the user picks among them, never a free revision. The branch name is passed as `refs/heads/<name>` and
  refused if it could read as an option or a revision expression; the base must be an ancestor of the tip
  (`merge-base --is-ancestor`). The range and its subjects are shown before any model runs.
- **Assess two commits (task 7b.4).** The same pack, consent and checks as a message, with the staged files
  listed as F1, F2, ... (files excluded by name are neither labelled nor named). The answer is only a proposal:
  GitFlux turns labels back into staged paths, drops labels the staging lacks and files placed twice, and never
  stages, unstages or commits for it. Highlighting a group only colours rows of the staging list of the same
  repository; closing the dialog clears it.
- **Secret check of a selection (tasks 7b.2 and 7b.3).** Gitleaks scans what the pack was read from: the staging,
  the worktree for a block not staged, or `git log` of `<base>..<head>` for a commit or a range (ids only, checked
  by the adapter). In history a finding counts when its file has excerpts, since later commits move its line.
- **Transport.** `QtHttpTransport` uses a fresh `QNetworkAccessManager` per request: no redirects (a 3xx is an
  error, the target is never called), no cookies or cache, a total timeout, a 1 MiB answer cap, cancellation. It
  logs nothing; transport errors keep only their category, never the URL.
- **API key.** Encrypted with `CryptoVault` on a worker, stored as `ai.provider.key` with the URL it was entered
  for; it is sent only to that URL, in the provider's header (`Authorization: Bearer`, `x-goog-api-key` or
  `x-api-key`; never in the body or the URL), and saving another URL removes it. It never reaches QML. Native
  providers send nothing without a key bound to their URL. Gemini carries the model id in the URL path, so only
  `[A-Za-z0-9._-]` is accepted there.
- **Answers.** Provider error texts are reduced to 300 bytes without controls; the proposal is plain text (no rich
  text) and changes the draft only through *Use subject* / *Use message*, for the repository it was generated for.
  A review is read line by line by `ai::bl::DraftReviewer`: a quote must be in the draft and a path must be a
  staged file the model was shown (never an excluded one), at most five findings, the rest counted as discarded;
  a suggested message is dropped if it repeats a flagged statement or names a file outside the staging.
  An explanation is read by `ai::bl::SelectionExplainer`: a line that cites no excerpt of the selection is dropped,
  and so is a summary or change that reports tests as run or passed; both are counted.
- **Native requests.** OpenAI requests carry `"store": false`; none of the requests declares tools. A refused or
  truncated answer is an error, never retried and never sent to another model.
- Tests: `tests/unit/ai_provider_unit_tests.cpp`, `tests/unit/ai_native_providers_unit_tests.cpp`,
  `tests/unit/ai_draft_review_unit_tests.cpp`, `tests/unit/ai_selection_explainer_unit_tests.cpp`,
  `tests/unit/ai_provider_desktop_tests.cpp` (fake loopback endpoint), `tests/integration/ai_evidence_integration_tests.cpp`.

## Managed local engine

The managed local engine (task 7.5 of [Phase 7](phase7-ai-assisted-commit-review-workflows.md)) runs
`gf_llm_worker` ([tools/llm_worker](../tools/llm_worker/README.md)), a separate process built on a pinned llama.cpp.

- **No server.** The worker opens no socket and writes no file. The request travels on its stdin as one JSON
  object (never on the command line), the answer comes back as JSON lines on stdout. One process per request,
  ended on completion or cancellation, so memory is returned and a crash in the model cannot reach the app.
- **Nothing logged.** llama.cpp's log callback is silenced and stderr goes to the null device: some llama.cpp
  errors (the grammar parser) print with `fprintf` and can quote the prompt. Errors are fixed English texts.
- **Prompt boundaries.** Template markers (`<|im_start|>`, `<|im_end|>`, `<think>`) are tokenized as special tokens
  only where GitFlux places them; instructions and repository data are tokenized as plain text, so a diff
  cannot close the user turn or open a system turn.
- **Bounded answers.** Every request carries a GBNF grammar: a subject line and at most 13 body lines of 90
  characters, with the repository's types when its history uses Conventional Commits.
- **Libraries.** The release build loads its CPU variant (`libggml-cpu-*`) and, from task 7.9, the Vulkan backend
  (`libggml-vulkan`) from the worker's own folder only; `GGML_BACKEND_PATH`, which makes ggml load any library it
  names, is removed at start. The Vulkan backend loads the system's Vulkan loader and GPU driver; without them it
  stays unloaded and the processor answers. The GPU name the worker reports is checked as printable ASCII of at most
  128 characters before it is shown.
- **Downloads.** `LocalEngineInstaller` takes the worker and the weights only from the catalog compiled into
  GitFlux (`LocalEngineCatalog`): pinned URL, exact size and SHA-256. Weights come from `huggingface.co` or its
  `*.hf.co` CDN at a fixed revision, the worker from GitHub releases; HTTPS on port 443 only, no userinfo, at most
  5 redirects, each checked against the same list. A download stops at the declared size, is resumed with
  `Range` only when the server answers 206 at the right offset, and is verified before an atomic rename; a wrong
  file is deleted, never resumed. Free space (file + 256 MiB) is checked before the first request.
- **Installed files.** Weights are data: owner read/write, never executable. A worker archive may contain only
  plain file names (no folders, `..`, drive letters); after extraction every entry must be a regular file, not
  a link, and only `gf_llm_worker` is made executable. A new version replaces the old one only once complete.
- **Packages.** `.github/workflows/llm-worker.yml` builds the worker from a pinned llama.cpp commit and publishes
  it on its own tag (`llm-worker-v<version>`). Each archive is flat, holds only regular files and the MIT notices,
  and is tested after extraction into an empty folder with the build folder moved away; on Windows with only the
  system folders on `PATH`. On Linux every library's RUNPATH must be `$ORIGIN`, and the package is also started on
  Ubuntu, Debian, Fedora and Arch containers. No OpenMP runtime is shipped (Linux libraries that need one are
  refused); the Windows C++ runtime DLLs are Microsoft's redistributable files. Not signed yet: GitFlux downloads with Qt, so no
  quarantine attribute or Mark of the Web is set, and only the catalog's SHA-256 vouches for the file.
- **Running it.** `QtLocalEngineRunner` starts the worker with no arguments, in its own folder, with a minimal
  environment (no `PATH`, proxy or token variables; on Windows only `SystemRoot` and `windir`) and stderr sent to
  the null device. It reads at most 4 MiB of stdout, kills the process on cancel, after 10 minutes or on a line
  that is not an event, and never shows the worker's own error text. A custom worker chosen in Settings must be
  an absolute path to an executable regular file, and is checked again before each run.
- **Consent.** Local generation sends nothing, so it has no confirmation step and is offered in **Local only**
  repositories; **Disabled** or AI off stops a running worker and closes the preview, and so does switching
  repository. Nothing starts on its own: the worker runs only on "Generate locally" or "Regenerate".
- Tests: `tests/unit/ai_local_engine_unit_tests.cpp` (protocol, prompt pieces, grammar, generator),
  `tests/unit/ai_local_runner_desktop_tests.cpp` (fake workers: environment, crash, garbage, timeout, cancel;
  the real worker with `GF_LLM_TEST_WORKER` and `GF_LLM_TEST_MODEL`), `tests/unit/ai_provider_desktop_tests.cpp`
  (Local only, cancel, repository switch), `tests/unit/ai_local_catalog_unit_tests.cpp`,
  `tests/unit/ai_local_installer_desktop_tests.cpp` (loopback server: resume, redirects, wrong offset, digest,
  size, space, hosts, unsafe archives),
  `tools/llm_worker/tests` through CTest (bad requests, missing model, bad grammar, context overflow, a diff with
  Qwen3 markers; nothing on stderr).

## HTTPS credentials for git

- The token reaches git only through the environment of that one git process (`GF_GIT_USERNAME`,
  `GF_GIT_PASSWORD`, `GF_GIT_HOST`) and a one-shot `credential.helper` given with `-c` (never written to the
  repository config, never on the command line). See `core/modules/git/bl/https_credential.hpp`.
- The helper answers only for the bound host: names compare case-insensitively, with or without the port,
  IPv6 literals included. It writes with `printf '%s\n'` (an `echo` mangles `-n`, `-e` or backslashes).
- The per-command variables are merged into the environment block: an inherited variable with the same name is
  replaced (Windows blocks stay sorted as `CreateProcess` requires; on POSIX `getenv` would read the first
  duplicate). Names with `=` or NUL and values with NUL are dropped. The block holding the password is wiped
  right after the process is created.
- **Process tree isolation & cancellation:** On Windows, each git command runs inside a dedicated Job Object; on POSIX
  (`NativeGitCommandExecutor::executePosix`), each git process is spawned in its own process group (`POSIX_SPAWN_SETPGROUP`,
  `FD_CLOEXEC` pipes, non-blocking `poll()`), and cancellation or timeout terminates the entire process group `-pid`
  (`SIGTERM` followed by a 200 ms grace period and `SIGKILL`) so helpers such as `git-remote-https` never outlive a
  cancelled clone or hold output pipes open.
- Tests: `tests/unit/core_git_unit_tests.cpp` ("Per-command environment variables..."),
  `tests/unit/home_hub_viewmodel_unit_tests.cpp` ("A clone in progress is single and stopped when the app closes"), and,
  on POSIX, `tests/integration/remote_merge_integration_tests.cpp` ("applyHttpsCredential feeds the token...").

## Provider profiles: late answers and token writes

- A repository listing carries a request key (`<profileId><US><request id>`) that the API client echoes back;
  `GitProfilesViewModel` drops any answer whose key is not the one in flight (profile switched A -> B -> A, a
  new token saved meanwhile).
- Saving and clearing a token bump a per-profile generation: an encryption that finishes after a later save or
  clear does not write its token back.
- Tests: `tests/unit/git_profiles_viewmodel_unit_tests.cpp`.

## Plugins: binary discovery, process execution, and arguments

- **Official-only policy (v1):** `PluginManagerService` accepts only `PluginOrigin::Official` descriptors and rejects
  `PluginOrigin::ThirdParty` with `ThirdPartyPluginsDisabled`.
- **Safe `PATH` lookup (CWE-427):** `NativeExternalProcessRunner::findExecutableInPath` delegates to
  `gf::infra::process::findExecutableInPathValue`, which accepts only absolute `PATH` directories and regular
  executable files, rejects base names containing path separators or `..`, and never searches the current directory.
- **Direct OS execution & resource bounds:** `NativeExternalProcessRunner::run` executes plugin binaries directly
  without a shell (`CreateProcessW` inside a Win32 Job Object on Windows; `posix_spawn` with its own process group on
  POSIX), enforces output size caps (`maxOutputBytes`) and timeouts, and terminates the entire child process tree on
  `std::stop_token` cancellation.
- **Argument injection defense:** `TokeiCodeStatsAdapter`, `GitleaksSecretScannerAdapter`, and
  `RipgrepCodeSearchAdapter` reject control characters in patterns/globs and always pass `--` before queries and
  repository paths so values starting with `-` are never parsed as options. `GitCliffAdapter` refuses `--tag` values
  starting with `-` or containing whitespace/control characters, and `ChangelogService::writeToRepositoryFile`
  validates the destination file through `core::resolvePathInsideRepo(..., RepoSymlinkPolicy::RejectAll)`.
- **Secret redaction & temporary report hygiene (`GitleaksSecretScannerAdapter`):** Gitleaks runs with `--redact` by
  default, writes its JSON report to a unique temporary file removed unconditionally via an RAII guard on scope exit,
  and `GitleaksJsonParser` masks any non-redacted secret preview before returning findings.
- **Verified precompiled binary installer (`PluginPrebuiltInstaller`):**
  - Accepts only `https://` URLs on port 443 for allowlisted official hosts (`github.com`,
    `objects.githubusercontent.com`, `release-assets.githubusercontent.com`) and validates every HTTP redirect hop
    manually against the same allowlist (max 5 redirects, 100 MiB cap).
  - Streams payloads into an isolated `.staging/` folder and verifies the exact pinned lowercase SHA-256 digest before
    any extraction or placement (`ChecksumMismatch` aborts and cleans staging).
  - For `.tar.gz`/`.zip` archives, inspects all archive entries before extraction, rejects absolute paths, Windows
    drive prefixes, control characters, and `..` traversal components (Zip-Slip), extracts only the single expected
    binary member, and verifies the extracted path with `core::resolvePathInsideRepo(..., RejectAll)` to refuse
    symlinks/junctions.
- Tests: `tests/unit/plugins_core_unit_tests.cpp`, `tests/integration/plugins_infra_integration_tests.cpp`,
  `tests/unit/plugins_viewmodel_unit_tests.cpp`.
