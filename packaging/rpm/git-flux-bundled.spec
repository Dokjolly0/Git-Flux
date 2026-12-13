# Git Flux with Qt bundled in /opt/git-flux, for Fedora 40+, RHEL 10+ and openSUSE Tumbleweed.
# Built by scripts/package/package_rpm.sh from the already-built AppDir: nothing is compiled here.
# (packaging/rpm/git-flux.spec instead builds from source against the distribution's Qt, e.g. for COPR.)
#
# Defines passed by package_rpm.sh: gf_version, gf_stage (the staged install root), gf_bundled_libs (a regex of
# the sonames shipped in /opt/git-flux/lib, so that rpm does not ask the system for them).

Name:           git-flux
Version:        %{gf_version}
Release:        1
Summary:        Git Flux — Modern local-first desktop Git client

License:        MIT
URL:            https://github.com/Dokjolly0/Git-Flux
ExclusiveArch:  x86_64

Requires:       git
# The git-filter-repo plugin (History Cleanup) is a Python 3 script; Python is never bundled
Recommends:     python3
# Loaded at runtime by Qt's TLS backend, so no ELF file names it
Requires:       libssl.so.3()(64bit)

# The bundled libraries satisfy each other: do not export them, and do not require them from the system
%global __provides_exclude_from ^/opt/git-flux/.*$
%global __requires_exclude ^(%{gf_bundled_libs})(\\(.*\\))*$
# Ship the files as they are (Qt is already stripped, no debuginfo to extract)
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none

%description
Git Flux is a high-performance, modern local-first Git client engineered in C++23
and Qt Quick. It features fast branch management, visual commit tree navigation,
side-by-side diff viewers with syntax highlighting, integrated conflict resolution,
stash management, an integrated terminal and multi-repository workspaces.

This package bundles its own Qt in /opt/git-flux and does not use the
distribution's Qt packages.

%install
cp -a %{gf_stage}/. %{buildroot}/

%files
/opt/git-flux
%{_bindir}/git_flux
%{_datadir}/applications/git-flux.desktop
%{_datadir}/icons/hicolor/256x256/apps/git-flux.png
%{_datadir}/icons/hicolor/512x512/apps/git-flux.png
%{_datadir}/pixmaps/git-flux.png
%{_datadir}/metainfo/com.gitflux.GitFlux.metainfo.xml
