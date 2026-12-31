<div style="text-align: center;">

# ⎇ Git Flux

### Ultra-Fast, Local-First, Multi-Repository Git Client

**Crafted with Modern C++23, Clean Architecture, and Hardware-Accelerated Qt Quick 6**

[![C++23](https://img.shields.io/badge/C%2B%2B-23-blue.svg?style=flat-square&logo=c%2B%2B)](https://en.cppreference.com/w/cpp/23)
[![Qt 6](https://img.shields.io/badge/Qt-6.6%2B-41CD52.svg?style=flat-square&logo=qt)](https://www.qt.io/)
[![Zero-Qt Core](https://img.shields.io/badge/Core-Zero--Qt-brightgreen.svg?style=flat-square)](#architecture-and-clean-design)
[![Platform](https://img.shields.io/badge/Platform-Linux%20%7C%20macOS%20%7C%20Windows-lightgrey.svg?style=flat-square)](#platform-support)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg?style=flat-square)](LICENSE)

<br/>

> **Git Flux** is a high-performance desktop Git client built for software engineers who manage complex multi-repository
> architectures, microservices, and monorepos. Born to replace bloated Electron-based Git GUIs, Git Flux pairs
> **sub-millisecond native OS execution** with an ergonomic, dark-themed **Qt Quick** interface.

</div>

---

## ⚡ Why Git Flux?

- **🚀 Blazing Native Performance:** Built in pure C++23. Utilizes `posix_spawn` on Linux/macOS and Win32 Job Objects on
  Windows to spawn Git processes with near-zero overhead. Memory usage is a tiny fraction of Chromium/Electron-based
  alternatives.
- **🛡️ Clean Architecture (Zero-Qt Core):** All domain logic, Porcelain Git parsers, SQLite repositories, and background
  worker threads live in pure standard C++23 without any dependency on GUI frameworks. Fully decoupled, portable, and
  testable in headless CI environments.
- **📂 Context-Driven Multi-Repository Management:**
    - **Home Hub:** Easily categorize repositories into customizable **Groups** or persistent **Workspaces**.
    - **Quick Open Modal (`⚡`):** Instant fuzzy-search switching across all registered repositories and groups.
    - **Multi-Tab Sessions:** Open dozens of repositories simultaneously without UI degradation.
- **🔄 Multi-Repository Batch Automation:**
    - Execute **Fetch All**, **Pull All**, and **Bulk Status** across entire Groups or Workspaces with a single click.
    - Configurable **Concurrency Limiter** (parallel semaphore) to protect network sockets and bandwidth.
    - **Failure Isolation:** An authentication error or remote outage on one repository does not abort the remaining
      repositories.
    - Per-repository progress telemetry, atomic outcome reporting, and cooperative cancellation.
- **⏱️ Reactive File System Watcher & Debouncing Engine:**
    - Intelligent event classification distinguishing internal Git mutations (`.git/HEAD`, `.git/refs/`, `.git/index`)
      from working directory changes.
    - Low-overhead noise filtering (ignores `.git/objects/`, `.git/logs/`, editor swap files, lockfiles).
    - Configurable quiet-period debouncing (200ms) with anti-starvation ceilings (1000ms) to consolidate high-frequency
      disk activity into clean, single batch updates.
- **🎯 Full-Featured Git Toolset:**
    - **Working Tree Panel:** Unstaged & Staged file models, file-level and hunk-level staging/unstaging, and
      discarding.
    - **Commit Box:** Summary, description, Amend Commit support, and Signed-off-by helpers.
    - **Diff Viewer & History:** Virtualized Unified, Side-by-Side, Hunk, and Blame views with on-demand syntax
      highlighting, configurable diff defaults/limits, rich Markdown/image previews, and streamed **File & Line
      History** (`git log -L`, `Ctrl+H` / `Ctrl+Shift+H`).
    - **Branch Manager:** Local & remote tracking branches, upstream configuration, fast-forward merges, switch, create,
      rename, and delete.
    - **Commit History Graph:** Chronological topological commit log with author avatars/initials, relative timestamps,
      short SHAs, and commit summaries.
    - **Stash Manager:** Push with optional untracked (`-u`) and keep-index, Apply, Pop, Drop, and Clear stashes with
      inline status notifications.
    - **Interactive Rebase & 3-Way Conflict Resolver:**
        - Live banner indicator for ongoing rebase operations with Continue, Skip, and Abort controls.
        - Hunk-by-hunk conflict resolution modal allowing developers to accept *Ours* (Current), *Theirs* (Incoming),
          *Base*, or *Combined* content.
- **🧩 Official Plugins (`Settings > Plugins`):**
    - Curated, zero-compromise CLI integrations with **SHA-256 verified precompiled downloads**, **System `PATH`**
      detection, or **Custom executable path** configuration across Windows (x64/ARM64), Linux (x64/ARM64), and macOS
      (x64/ARM64). See [docs/plugins.md](docs/plugins.md).
    - **Tokei (`Ctrl+Shift+L`):** Instant repository code statistics by language with chart, filter/sort, and Markdown
      export.
    - **Gitleaks (`Ctrl+Shift+K`):** Secret, API key, and token scanner across working tree, staged changes, or Git
      history, with scan limits set before starting, live progress, and per-finding inspection.
    - **git-cliff (`Ctrl+Shift+G`):** Conventional Commits Markdown changelog generator with virtualized preview and
      safe in-repo `CHANGELOG.md` export.
    - **ripgrep (`Ctrl+Shift+F`):** Full-text and regex code search across the active repository or all open workspace
      tabs.
    - **git-filter-repo (History Cleanup):** Pick from every path, author and tag the history ever had, then remove
      files, big blobs or leaked secrets from every commit with a typed plan, preflight checks, an automatic verified backup with rollback, and a
      lease-protected force push. Needs Python 3 (not bundled).
- **💻 Integrated Terminal:**
    - Multi-tab native terminal docked per repository with shell-aware command completion, `PATH` executable discovery,
      ghost-text autosuggestions, and PTY no-echo password prompt masking.
    - Command history saved per repository (secrets and space-prefixed lines are not saved) with **Ctrl+R** search.
    - Multi-line commands: Shift+Enter adds a line, and Enter continues an unfinished command following the active
      shell's rules.
    - Preferences for opening at startup or with a repository, default shell, font size, pager, scrollback, and
      suggestions.
- **⚙️ Settings & Localization:**
    - **Settings modal** persisted in the local SQLite database: language, themes, default clone folder, visible Home
      sections, diff defaults, terminal preferences and history, customizable keyboard shortcuts, and plugin
      configuration.
    - **English and Italian UI**, switchable at runtime without a restart (the system language is used on first run).
      See [docs/settings-and-i18n.md](docs/settings-and-i18n.md) and [CHANGELOG.md](CHANGELOG.md).

---

## Architecture and Clean Design

Git Flux strictly follows **Clean Architecture** / **Hexagonal Architecture** principles. The application is divided
into three completely decoupled layers:

```mermaid
flowchart TD
    subgraph Presentation["1. Presentation Layer (Desktop / Qt Quick 6)"]
        QML["Qt Quick 6 / QML UI\n(HomeHub, WorkspaceSession, Modals)"]
        VM["MVVM ViewModels\n(WorkspaceSessionVM, BatchOperationsVM, etc.)"]
        Boot["Composition Root / AppBootstrap"]
    end

    subgraph Infrastructure["2. Infrastructure Layer"]
        NativeGit["Native Git CLI Adapter\n(posix_spawn / Win32 Job Objects)"]
        QtGit["Qt Git Process Adapter (Optional Benchmark)"]
        SQLite["SQLite 3 Persistence Store\n(Repositories, Groups, Workspaces)"]
        NativeWatcher["Native Polling / Inotify FS Watcher"]
    end

    subgraph Core["3. Core Domain & Application Layer (Zero-Qt C++23)"]
        DomainBO["Business Objects & Domain Models\n(WorkingTree, Diffs, Branches, Batches, Tasks)"]
        GitBL["Git Business Services\n(WorkingTree, Staging, Diffs, Branches, Stash, Rebase, Conflicts)"]
        BatchBL["MultiRepoBatchCoordinator\n(Concurrency Limiter, Deduplication, Failure Isolation)"]
        TaskBL["BackgroundTaskRunner\n(C++20 Worker Pool, Priority Queue, std::stop_token)"]
        WatcherBL["GitRepositoryWatcherService & FsEventDebouncer"]
        Ports["Abstract Ports & Interfaces\n(IRepositoryGitOps, IFsWatcherPort, Stores)"]
    end

    QML --> VM
    VM --> Boot
    Boot --> Core
    Boot --> Infrastructure
    Infrastructure -.->|Implements Ports| Ports
    GitBL --> Ports
    BatchBL --> Ports
    BatchBL --> TaskBL
    WatcherBL --> Ports
```

### Dependency Rules:

1. **Zero-Qt in Core:** `src/core/` does not include `<QObject>`, `<QString>`, or any Qt header. It compiles in 100%
   standard C++23.
2. **Explicit Composition Root:** Dependencies are wired at startup in `src/desktop/bootstrap/app_bootstrap.cpp`.
   ViewModels receive pure C++ domain services through constructor injection.
3. **Thread-Safe Dispatching:** Background worker notifications (e.g., File System Watcher debounced batches, Task
   Runner progress) are dispatched onto Qt's main GUI thread using
   `QMetaObject::invokeMethod(..., Qt::QueuedConnection)`.

---

## 📂 Project Structure

```text
GitFlux/
├── CMakeLists.txt              # Unified CMake configuration (targets, presets, warnings)
├── CMakePresets.json           # Native CMake Presets for Linux and Windows
├── assets/                     # Visual assets, logos, and fonts
├── docs/                       # Architectural specifications & phase documentation
│   ├── plan.md                 # Complete project roadmap & technical plan
│   ├── phase0-benchmarks.md    # Sub-process performance benchmarks (posix_spawn vs QProcess)
│   ├── phase1-foundation.md    # Domain entities, SQLite stores, registry
│   ├── phase2-working-tree.md  # Working tree, status, stage, diff, commit
│   ├── phase3-branches.md      # Branch manager, remote operations, commit log
│   ├── phase4-stashing.md      # Stash manager, rebase, 3-way conflict resolver
│   ├── phase5-performance.md   # Watchers, debouncing, task runner, batch coordinator
│   ├── phase6-workspace-customization-docking-layouts.md  # Docking and context menus
│   ├── security.md             # Rules for untrusted repository input (shell, git args, paths, secrets)
│   ├── coding-rules.md         # Cross-cutting C++ rules (UTF-8 paths, noexcept, lifetimes)
│   ├── audit-remediation.md    # Status of every finding of the December 2026 code audit
│   └── ui/ui-kit.md            # UI kit conventions (Flux* controls, readability, URL helpers)
├── scripts/
│   └── linux/                  # Developer utilities (build.sh, test.sh, run.sh, clean.sh, check.sh)
├── src/
│   ├── core/                   # 100% Zero-Qt C++23 Core
│   │   ├── modules/
│   │   │   ├── git/            # Domain BO, ports & BL services (status, diff, branch, stash, rebase, batch)
│   │   │   ├── repositories/   # Repository registry & path resolution
│   │   │   ├── groups/         # Group domain services
│   │   │   ├── workspaces/     # Workspace domain services
│   │   │   ├── layouts/        # Dock tree and panel geometry
│   │   │   └── tasks/          # Background worker pool & cooperative task runner
│   │   └── shared/             # Common domain primitives (StrongId, timestamps)
│   ├── infrastructure/         # External adapters & system integrations
│   │   ├── git/                # Native OS Git CLI executor (posix_spawn / Windows)
│   │   ├── persistence/        # SQLite 3 schema migrations & store implementations
│   │   └── watcher/            # Native file system polling and inotify adapters
│   └── desktop/                # Presentation Layer (Qt Quick 6 / QML)
│       ├── bootstrap/          # Composition Root (AppBootstrap)
│       ├── viewmodels/         # MVVM ViewModels (QAbstractItemModel adapters)
│       └── ui/qml/             # Modern dark QML views, modals, and FluxTheme
├── tests/
│   ├── unit/                   # Fast Catch2 unit tests (Core, Persistence, MVVM)
│   └── integration/            # Real-world Git repository integration tests
├── third_party/
│   └── sqlite/                 # Embedded SQLite 3 amalgamation library
└── tools/
    └── fixture_gen/            # Synthetic Git repository fixture generator
```

---

## 📦 Installation (Linux)

Every Linux package ships its own Qt, so it does not depend on the distribution's Qt packages. They run on any
distribution with **glibc 2.39 or newer**: Ubuntu 24.04+, Debian 13+, Fedora 40+, Arch Linux, openSUSE Tumbleweed.
Ubuntu 22.04 and older are not supported.

| Distribution             | Package                                  | Install                                                     |
|:-------------------------|:-----------------------------------------|:------------------------------------------------------------|
| **Any (one line)**       | —                                        | `curl -fsSL https://dokjolly0.github.io/Git-Flux/install.sh \| sudo bash` |
| **Ubuntu / Debian**      | `git-flux_<v>_amd64.deb` (or APT repo)   | `sudo apt install ./git-flux_<v>_amd64.deb`                 |
| **Fedora / openSUSE**    | `git-flux-<v>-1.x86_64.rpm`              | `sudo dnf install ./git-flux-<v>-1.x86_64.rpm`              |
| **Arch / Manjaro**       | `git-flux-<v>-1-x86_64.pkg.tar.zst`      | `sudo pacman -U git-flux-<v>-1-x86_64.pkg.tar.zst`          |
| **Any distribution**     | `git-flux-<v>-x86_64.AppImage`           | `chmod +x git-flux-*.AppImage && ./git-flux-*.AppImage`     |
| **Any, no install**      | `git-flux-<v>-linux-x86_64.tar.gz`       | extract, then run `git-flux-<v>/git_flux`                   |

The deb, rpm and Arch packages install into `/opt/git-flux` with a `git_flux` command in `/usr/bin`, and use the
system's OpenSSL 3. The AppImage and the tarball also carry OpenSSL. Downloads are on the
[releases page](https://github.com/Dokjolly0/Git-Flux/releases/latest).

To build the packages yourself (into `build/packages`):

```bash
export QT_ROOT_DIR=$HOME/Qt/6.12.1/gcc_64            # scripts/linux/install_qt.sh
./scripts/package/package_linux_in_docker.sh         # all formats, in Ubuntu 24.04 like the release
./scripts/package/package_linux_in_docker.sh package_deb.sh   # only the .deb
sudo apt install ./build/packages/git-flux_*_amd64.deb
```

The scripts in `scripts/package/` also run directly on the host, but the packages then need that host's glibc or newer.

---

## 🛠️ Prerequisites & Toolchain

### Platform Support

Git Flux targets **Linux**, **macOS**, and **Windows** using native OS Git process execution and hardware-accelerated Qt Quick 6.

| Requirement         | Minimum Version                 | Note                                                        |
|:--------------------|:--------------------------------|:------------------------------------------------------------|
| **C++ Compiler**    | GCC 13+ / Clang 16+ / MSVC 2022 | Must support ISO C++23 (`-std=c++23`)                       |
| **CMake**           | 3.25+                           | Required for `CMakePresets.json` version 6                  |
| **Build Generator** | Ninja / Visual Studio           | Ninja is recommended for ultra-fast builds                  |
| **Qt Framework**    | Qt 6.12 LTS (`.qt-version`)     | Components: `Core`, `Gui`, `Quick`, `Qml`, `QuickControls2`, `Svg`, `LinguistTools` |
| **Git CLI**         | 2.30+                           | Standard system Git installed and available in `$PATH`      |

---

## 🚀 Quick Start (Linux)

Git Flux includes ready-to-use developer scripts in [`scripts/linux/`](scripts/linux/):

### 0. Install the Project's Qt

The project builds with exactly the Qt version in [`.qt-version`](.qt-version) (Qt 6.12 LTS), the same one CI and the
release use; CMake refuses older versions. Install it once with aqtinstall and point the build at it:

```bash
./scripts/linux/install_qt.sh                     # installs into ~/Qt
export QT_ROOT_DIR=$HOME/Qt/6.12.1/gcc_64         # add to your shell profile
```

### 1. Build the Desktop Application

```bash
# Standard desktop build (builds build/qt-linux/git_flux)
./scripts/linux/build.sh

# Or build only the Zero-Qt Core (no Qt dependencies required)
./scripts/linux/build.sh --core
```

### 2. Run the Test Suites

```bash
# Run all tests (unit, viewmodels, and real Git integration tests)
./scripts/linux/test.sh

# Filter tests by suite or regex pattern
./scripts/linux/test.sh -f viewmodels
./scripts/linux/test.sh -f watcher

# Run headless startup smoke test
./scripts/linux/test.sh --smoke
```

### 3. Launch Git Flux

```bash
# Launch the desktop UI
./scripts/linux/run.sh

# Auto-rebuild before launching
./scripts/linux/run.sh --build

# Run under GDB for debugging
./scripts/linux/run.sh --gdb
```

### 4. Full Pre-Commit / CI Verification

```bash
# Executes complete verification pipeline (Core build/test + Desktop build/test + Smoke test)
./scripts/linux/check.sh
```

---

## 🪟 Quick Start (Windows)

Git Flux includes ready-to-use PowerShell developer scripts in [`scripts/windows/`](scripts/windows/):

### 1. Build the Desktop Application

```powershell
# Standard desktop build (builds build/qt-msvc)
.\scripts\windows\build.ps1

# Or build only the Zero-Qt Core (no Qt dependencies required)
.\scripts\windows\build.ps1 -Core
```

### 2. Run the Test Suites

```powershell
# Run all tests (unit, viewmodels, and real Git integration tests)
.\scripts\windows\test.ps1

# Filter tests by suite or regex pattern
.\scripts\windows\test.ps1 -Filter viewmodels
.\scripts\windows\test.ps1 -Filter watcher

# Run headless startup smoke test
.\scripts\windows\test.ps1 -Smoke
```

### 3. Launch Git Flux

```powershell
# Launch the desktop UI (clean GUI without terminal window)
.\scripts\windows\run.ps1

# Launch with live debug console output attached
.\scripts\windows\run.ps1 -Debug

# Auto-rebuild before launching
.\scripts\windows\run.ps1 -Build

# Launch under Visual Studio Debugger
.\scripts\windows\run.ps1 -VisualStudio
```

### 4. Full Pre-Commit / Local Verification

```powershell
# Executes complete verification pipeline (Core build/test + Desktop build/test + Smoke test)
.\scripts\windows\check.ps1
```

---

## 💻 Standard CMake Presets

You can also use standard CMake commands across all supported platforms:

```bash
# Configure
cmake --preset linux-qt-release

# Build
cmake --build --preset linux-qt-release -j$(nproc)

# Test
ctest --preset linux-qt-release --output-on-failure

# Zero-Qt Core only build
cmake --preset linux-core-release
cmake --build --preset linux-core-release
ctest --preset linux-core-release
```

---

## 🧪 Testing & Verification

The codebase maintains rigorous automated test coverage divided into:

- **Core Domain & Parser Unit Tests:** Porcelain status parser, unified diff parser, conflict marker parser, and
  debouncer timing tests with simulated clocks.
- **SQLite Persistence Tests:** In-memory SQLite connection, database schema migration validation, CRUD and
  transactional consistency for repositories, groups, and workspaces.
- **MVVM ViewModel Tests:** Comprehensive state tests covering staging, diff line list models, branch switching, stash
  operations, rebase workflows, 3-way conflict hunks, and batch operations.
- **Integration Tests:** Execute commands against deterministic real Git repositories dynamically created on disk,
  verifying staging, remote fetching, merging, rebasing, and watcher auto-flush.
- **Headless Smoke Test:** Validates that Qt Quick QML components, types, and the Composition Root instantiate
  successfully without display crashes (`git_flux --test-startup`).
- **Continuous Integration & Release Safety:** `.github/workflows/ci.yml` runs read-only multi-platform builds and tests
  (Ubuntu 24.04, Windows MSVC 2022 and macOS, all with the Qt from `.qt-version`) on `develop`, pull requests, and manual
  dispatches (with optional temporary dry-run packaging artifacts). `.github/workflows/release.yml` builds the Linux
  packages from one AppDir (`scripts/package/package_all_linux.sh`), installs and starts each one in clean Ubuntu 24.04 /
  26.04, Debian 13, Fedora and Arch containers (`scripts/package/verify_linux_package.sh`), restricts GitHub Release,
  WinGet, and GitHub Pages publication to `main` / `v*` tags and defaults manual `workflow_dispatch` runs to
  `dry_run: true`.

---

## 🗺️ Roadmap & Current Status

- [x] **Phase 1: Foundation & Persistence** (Clean Architecture, SQLite stores, Repository/Group/Workspace registry)
- [x] **Phase 2: Working Tree & Session Management** (Status, staging, unified diffs, commits, tabs, Quick Open)
- [x] **Phase 3: Branching, Merging & Remote Operations** (Branch manager, remotes, commit history log)
- [x] **Phase 4: Stashing, Rebase & 3-Way Conflict Resolution** (Stash manager, rebase engine, hunk conflict resolver)
- [x] **Phase 5: Performance, Watchers & Multi-Repo Automation** (Debounced FS watcher, worker pool, batch coordinator)
- [ ] **[Phase 6: Advanced Workspace Customization & Docking Layouts](docs/phase6-workspace-customization-docking-layouts.md)** (Draggable panel layouts, workspace presets, customizable context actions). Implementation and Linux checks complete. Windows and macOS checks pending in CI.
- [ ] **[Phase 7: AI-Assisted Commit & Review Workflows](docs/phase7-ai-assisted-commit-review-workflows.md)** (Optional AI, off by default. Git context engine for staged changes, OpenAI-compatible endpoints first, then native providers and a managed local engine). Proposal and offline context benchmarks. Implementation not started.

---

## 📄 License

Git Flux is open-source software licensed under the [MIT License](LICENSE).
Contributions, bug reports, and suggestions are welcome!

See the [Privacy Policy](PRIVACY.md) for how Git Flux stores tokens and what it sends over the network.
