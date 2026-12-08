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
