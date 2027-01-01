Name:           git-flux
Version:        0.5.0
Release:        1%{?dist}
Summary:        Git Flux — Modern local-first desktop Git client

License:        MIT
URL:            https://github.com/dokjolly/GitFlux
Source0:        %{name}-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  cmake >= 3.25
BuildRequires:  ninja-build
BuildRequires:  qt6-qtbase-devel >= 6.12
BuildRequires:  qt6-qtdeclarative-devel >= 6.12
BuildRequires:  qt6-qtsvg-devel >= 6.12
BuildRequires:  qt6-qttools-devel >= 6.12
BuildRequires:  openssl-devel
BuildRequires:  sqlite-devel

Requires:       git
# The git-filter-repo plugin (History Cleanup) is a Python 3 script; Python is never bundled
Recommends:     python3
Requires:       qt6-qtbase >= 6.12
Requires:       qt6-qtdeclarative >= 6.12
Requires:       qt6-qtsvg >= 6.12

%description
Git Flux is a high-performance, modern local-first Git client engineered in C++23
and Qt Quick 6. It features blazing fast branch management, visual commit tree
navigation, side-by-side diff viewers with rich syntax highlighting, integrated
conflict resolution, stash management, and multi-repository workspaces.

%prep
%autosetup

%build
%cmake -G Ninja \
    -DGF_BUILD_DESKTOP=ON \
    -DGF_BUILD_TESTING=OFF \
    -DGF_BUILD_BENCHMARKS=OFF
%cmake_build

%install
%cmake_install

%files
%{_bindir}/git_flux
%{_datadir}/applications/git-flux.desktop
%{_datadir}/icons/hicolor/256x256/apps/git-flux.png
%{_datadir}/icons/hicolor/512x512/apps/git-flux.png
%{_datadir}/pixmaps/git-flux.png
%{_datadir}/metainfo/com.gitflux.GitFlux.metainfo.xml

%changelog
* Fri Jan 01 2027 GitFlux Team <support@gitflux.org> - 0.5.0-1
- History Cleanup plugin (git-filter-repo), hunk and line staging, background auto-fetch, avatars from the remote's server, layout presets by section, Code Statistics exclusions and views

* Sat Dec 12 2026 GitFlux Team <support@gitflux.org> - 0.4.0-1
- Qt 6.12 LTS, Linux packages with Qt bundled, terminal history and preferences, multi-line commands, Gitleaks scan options and finding inspection

* Thu Dec 10 2026 GitFlux Team <support@gitflux.org> - 0.3.0-1
- Add official curated plugins (Tokei, Gitleaks, git-cliff, ripgrep), terminal completion/PTY upgrades, line history, diff virtualization, audit hardening, and complete Italian localization

* Sat Nov 07 2026 GitFlux Team <support@gitflux.org> - 0.1.0-1
- Initial release
