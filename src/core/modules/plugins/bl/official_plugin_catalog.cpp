#include "core/modules/plugins/bl/official_plugin_catalog.hpp"

namespace gf::plugins::bl
{
    OfficialPluginCatalog::OfficialPluginCatalog()
    {
        bo::PluginDescriptor tokei;
        tokei.id = std::string(bo::kTokeiPluginId);
        tokei.displayName = "Tokei";
        tokei.summary = "Fast repository code statistics broken down by language (files, code, comments, blanks).";
        tokei.homepageUrl = "https://github.com/XAMPPRocky/tokei";
        tokei.license = "MIT / Apache-2.0";
        tokei.origin = bo::PluginOrigin::Official;
        tokei.capability = bo::PluginCapability::CodeStats;
        tokei.executableBaseName = "tokei";
        tokei.latestVersion = "12.1.2";

        // Verified upstream GitHub Release assets for XAMPPRocky/tokei v12.1.2.
        // Note: macOS Apple Silicon (macos-arm64) has no native prebuilt asset in upstream v12.1.2,
        // so on macos-arm64 GitFlux defaults cleanly to System PATH / Custom path (e.g. Homebrew).
        tokei.releaseAssets = {
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsX64,
                .downloadUrl = "https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei-x86_64-pc-windows-msvc.exe",
                .sha256Hex = "b1d6c4b18f5fa238bd2c6e47caa65a7a3e4a1bd0de6df0b7c19c8083c941f57b",
                .archiveKind = bo::ArchiveKind::RawExecutable,
                .binaryRelativePathInArchive = "",
                .expectedSizeBytes = 3282944ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxX64,
                .downloadUrl = "https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei-x86_64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "c8c5c4ab9e1ff47e745de70f4af3214078657399fa7a0da0b5f209d780e49978",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "tokei",
                .expectedSizeBytes = 2121977ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxArm64,
                .downloadUrl = "https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei-aarch64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "ef514fd12cfc3ee2d1725e5ecb866ee1123163004879ec285b22f3323389ebe2",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "tokei",
                .expectedSizeBytes = 2027060ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsX64,
                .downloadUrl = "https://github.com/XAMPPRocky/tokei/releases/download/v12.1.2/tokei-x86_64-apple-darwin.tar.gz",
                .sha256Hex = "2af8abb6a08b0513f9d16ca2c7cd37949b858d2a3e3227be8cc412b3b4937d5b",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "tokei",
                .expectedSizeBytes = 1591336ULL,
            },
        };

        plugins_.push_back(std::move(tokei));

        // 2. Gitleaks — Secret & credential scanner (v8.30.1)
        bo::PluginDescriptor gitleaks;
        gitleaks.id = std::string(bo::kGitleaksPluginId);
        gitleaks.displayName = "Gitleaks";
        gitleaks.summary = "Detect hardcoded secrets, API keys, and tokens in staged changes, working tree, or Git history.";
        gitleaks.homepageUrl = "https://github.com/gitleaks/gitleaks";
        gitleaks.license = "MIT";
        gitleaks.origin = bo::PluginOrigin::Official;
        gitleaks.capability = bo::PluginCapability::SecretScanner;
        gitleaks.executableBaseName = "gitleaks";
        gitleaks.latestVersion = "8.30.1";
        gitleaks.releaseAssets = {
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsX64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_windows_x64.zip",
                .sha256Hex = "d29144deff3a68aa93ced33dddf84b7fdc26070add4aa0f4513094c8332afc4e",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "gitleaks.exe",
                .expectedSizeBytes = 8438883ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsArm64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_windows_arm64.zip",
                .sha256Hex = "b95f5e4f5c425cedca7ee203d9afd29597e692c4924a12ed42f970537c72cc0f",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "gitleaks.exe",
                .expectedSizeBytes = 7701820ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxX64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_linux_x64.tar.gz",
                .sha256Hex = "551f6fc83ea457d62a0d98237cbad105af8d557003051f41f3e7ca7b3f2470eb",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "gitleaks",
                .expectedSizeBytes = 8230402ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxArm64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_linux_arm64.tar.gz",
                .sha256Hex = "e4a487ee7ccd7d3a7f7ec08657610aa3606637dab924210b3aee62570fb4b080",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "gitleaks",
                .expectedSizeBytes = 7601421ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsX64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_darwin_x64.tar.gz",
                .sha256Hex = "dfe101a4db2255fc85120ac7f3d25e4342c3c20cf749f2c20a18081af1952709",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "gitleaks",
                .expectedSizeBytes = 8359235ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsArm64,
                .downloadUrl = "https://github.com/gitleaks/gitleaks/releases/download/v8.30.1/gitleaks_8.30.1_darwin_arm64.tar.gz",
                .sha256Hex = "b40ab0ae55c505963e365f271a8d3846efbc170aa17f2607f13df610a9aeb6a5",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "gitleaks",
                .expectedSizeBytes = 7897593ULL,
            },
        };
        plugins_.push_back(std::move(gitleaks));

        // 3. git-cliff — Changelog generator (v2.14.2)
        bo::PluginDescriptor gitCliff;
        gitCliff.id = std::string(bo::kGitCliffPluginId);
        gitCliff.displayName = "git-cliff";
        gitCliff.summary = "Generate structured Markdown changelogs from Git history and Conventional Commits.";
        gitCliff.homepageUrl = "https://github.com/orhun/git-cliff";
        gitCliff.license = "MIT / Apache-2.0";
        gitCliff.origin = bo::PluginOrigin::Official;
        gitCliff.capability = bo::PluginCapability::ChangelogGenerator;
        gitCliff.executableBaseName = "git-cliff";
        gitCliff.latestVersion = "2.14.2";
        gitCliff.releaseAssets = {
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsX64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-x86_64-pc-windows-msvc.zip",
                .sha256Hex = "6ece2112b3f4af462190ecbea4aeb1315fff6af415629b597f84319073c31131",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff.exe",
                .expectedSizeBytes = 7428304ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsArm64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-aarch64-pc-windows-msvc.zip",
                .sha256Hex = "5fb69daea6e47daebd91abbd4c24cfb74c13547c96fa7e5a252f8f7a3c7585aa",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff.exe",
                .expectedSizeBytes = 6945947ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxX64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-x86_64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "24f397c733add5390fdceee3a2088588ab0d5f944ce00d34cb7029b888cf2db4",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff",
                .expectedSizeBytes = 7782813ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxArm64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-aarch64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "69e208f6e4baef3a0f9b759d5f44223aa9336b86c691072a3d0c98d35a816e69",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff",
                .expectedSizeBytes = 7181645ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsX64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-x86_64-apple-darwin.tar.gz",
                .sha256Hex = "4e647d2deb152aca1e987f225cf42b080b991dd98f3bce4027ef95446d982ac3",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff",
                .expectedSizeBytes = 7269932ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsArm64,
                .downloadUrl = "https://github.com/orhun/git-cliff/releases/download/v2.14.2/git-cliff-2.14.2-aarch64-apple-darwin.tar.gz",
                .sha256Hex = "a0be97e237d440d34c5e508ec21d070b2c85cbb8be48a46a56f9a4e8bd247f05",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "git-cliff-2.14.2/git-cliff",
                .expectedSizeBytes = 6783346ULL,
            },
        };
        plugins_.push_back(std::move(gitCliff));

        // 4. ripgrep — Fast repository & workspace full-text search (16.0.0)
        bo::PluginDescriptor ripgrep;
        ripgrep.id = std::string(bo::kRipgrepPluginId);
        ripgrep.displayName = "ripgrep";
        ripgrep.summary = "Blazing-fast full-text and regex search across the active repository or all open workspace tabs.";
        ripgrep.homepageUrl = "https://github.com/BurntSushi/ripgrep";
        ripgrep.license = "MIT / Unlicense";
        ripgrep.origin = bo::PluginOrigin::Official;
        ripgrep.capability = bo::PluginCapability::CodeSearch;
        ripgrep.executableBaseName = "rg";
        ripgrep.latestVersion = "16.0.0";
        ripgrep.releaseAssets = {
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsX64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-x86_64-pc-windows-msvc.zip",
                .sha256Hex = "f418ae83e63046a94a7b5f3a44bf3a169f66e689164856ecee02547131c73931",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-x86_64-pc-windows-msvc/rg.exe",
                .expectedSizeBytes = 1782487ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::WindowsArm64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-aarch64-pc-windows-msvc.zip",
                .sha256Hex = "3302ede09745d33ca2b287bf3c6434c54cb35c3b408a7d3a265939961add5a1a",
                .archiveKind = bo::ArchiveKind::Zip,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-aarch64-pc-windows-msvc/rg.exe",
                .expectedSizeBytes = 1672586ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxX64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-x86_64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "165451eaf35f977c0bd6cff1fb93e4fcce0ebd87e90a4b5e976507baf50f4a03",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-x86_64-unknown-linux-gnu/rg",
                .expectedSizeBytes = 1970751ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::LinuxArm64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-aarch64-unknown-linux-gnu.tar.gz",
                .sha256Hex = "0b0bddcfaf42be1f3c56bf929d70defd1a2d96f2577aecbd7029a3734ddb4740",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-aarch64-unknown-linux-gnu/rg",
                .expectedSizeBytes = 1857628ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsX64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-x86_64-apple-darwin.tar.gz",
                .sha256Hex = "aa9183b0e0bfac03c5818895ad18b75001c402d230063898abfe5a58cd413caa",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-x86_64-apple-darwin/rg",
                .expectedSizeBytes = 1855282ULL,
            },
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::MacOsArm64,
                .downloadUrl = "https://github.com/BurntSushi/ripgrep/releases/download/16.0.0/ripgrep-16.0.0-aarch64-apple-darwin.tar.gz",
                .sha256Hex = "5a145656d5067144001bfce6648767fd3254599aa736f1ffdb7fb907760b8ca1",
                .archiveKind = bo::ArchiveKind::TarGz,
                .binaryRelativePathInArchive = "ripgrep-16.0.0-aarch64-apple-darwin/rg",
                .expectedSizeBytes = 1750703ULL,
            },
        };
        plugins_.push_back(std::move(ripgrep));

        // 5. git-filter-repo — History analysis and rewriting (v2.47.0)
        // A single Python 3 script: one platform-independent asset, pinned by SHA-256, run by the
        // system's Python interpreter (never bundled).
        bo::PluginDescriptor filterRepo;
        filterRepo.id = std::string(bo::kGitFilterRepoPluginId);
        filterRepo.displayName = "git-filter-repo";
        filterRepo.summary = "Analyze repository history and rewrite it safely: remove files, strip large blobs, purge leaked secrets.";
        filterRepo.homepageUrl = "https://github.com/newren/git-filter-repo";
        filterRepo.license = "MIT";
        filterRepo.origin = bo::PluginOrigin::Official;
        filterRepo.capability = bo::PluginCapability::HistoryRewriter;
        filterRepo.runtime = bo::PluginRuntime::Python3;
        filterRepo.minRuntimeVersion = "3.6";
        filterRepo.executableBaseName = "git-filter-repo";
        filterRepo.latestVersion = "2.47.0";
        filterRepo.releaseAssets = {
            bo::PluginReleaseAsset{
                .platform = bo::PlatformTarget::Any,
                .downloadUrl = "https://raw.githubusercontent.com/newren/git-filter-repo/v2.47.0/git-filter-repo",
                .sha256Hex = "67447413e273fc76809289111748870b6f6072f08b17efe94863a92d810b7d94",
                .archiveKind = bo::ArchiveKind::RawExecutable,
                .binaryRelativePathInArchive = "",
                .expectedSizeBytes = 210911ULL,
            },
        };
        plugins_.push_back(std::move(filterRepo));
    }

    std::vector<bo::PluginDescriptor> OfficialPluginCatalog::listPlugins() const
    {
        return plugins_;
    }

    std::optional<bo::PluginDescriptor> OfficialPluginCatalog::findPlugin(const std::string_view pluginId) const
    {
        for (const auto& plugin : plugins_)
        {
            if (plugin.id == pluginId)
            {
                return plugin;
            }
        }
        return std::nullopt;
    }
} // namespace gf::plugins::bl
