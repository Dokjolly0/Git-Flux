#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bo
{
    inline constexpr std::string_view kTokeiPluginId = "tokei";
    inline constexpr std::string_view kGitleaksPluginId = "gitleaks";
    inline constexpr std::string_view kGitCliffPluginId = "git-cliff";
    inline constexpr std::string_view kRipgrepPluginId = "ripgrep";
    inline constexpr std::string_view kGitFilterRepoPluginId = "git-filter-repo";

    /// Origin of a plugin descriptor.
    /// In v1 only `Official` plugins are accepted by PluginManagerService; `ThirdParty` is reserved
    /// so future community/local-manifest catalogs can integrate cleanly through the same contracts.
    enum class PluginOrigin
    {
        Official,
        ThirdParty
    };

    [[nodiscard]] constexpr std::string_view toCode(const PluginOrigin origin) noexcept
    {
        switch (origin)
        {
        case PluginOrigin::Official: return "official";
        case PluginOrigin::ThirdParty: return "third_party";
        }
        return "official";
    }

    /// High-level functional capability exposed by a plugin.
    enum class PluginCapability
    {
        CodeStats,
        SecretScanner,
        ChangelogGenerator,
        CodeSearch,
        HistoryRewriter
    };

    [[nodiscard]] constexpr std::string_view toCode(const PluginCapability capability) noexcept
    {
        switch (capability)
        {
        case PluginCapability::CodeStats: return "code_stats";
        case PluginCapability::SecretScanner: return "secret_scanner";
        case PluginCapability::ChangelogGenerator: return "changelog_generator";
        case PluginCapability::CodeSearch: return "code_search";
        case PluginCapability::HistoryRewriter: return "history_rewriter";
        }
        return "code_stats";
    }

    /// What runs a plugin's executable. `Native` binaries are spawned directly; a `Python3` plugin is a
    /// script handed to a Python 3 interpreter found on the system (GitFlux never bundles Python).
    enum class PluginRuntime
    {
        Native,
        Python3
    };

    [[nodiscard]] constexpr std::string_view toCode(const PluginRuntime runtime) noexcept
    {
        switch (runtime)
        {
        case PluginRuntime::Native: return "native";
        case PluginRuntime::Python3: return "python3";
        }
        return "native";
    }

    /// How GitFlux locates the executable for a plugin.
    enum class BinaryResolutionMode
    {
        Managed,
        SystemPath,
        CustomPath
    };

    [[nodiscard]] constexpr std::string_view toCode(const BinaryResolutionMode mode) noexcept
    {
        switch (mode)
        {
        case BinaryResolutionMode::Managed: return "managed";
        case BinaryResolutionMode::SystemPath: return "system";
        case BinaryResolutionMode::CustomPath: return "custom";
        }
        return "managed";
    }

    [[nodiscard]] inline std::optional<BinaryResolutionMode> parseBinaryResolutionMode(const std::string_view text) noexcept
    {
        if (text == "managed") return BinaryResolutionMode::Managed;
        if (text == "system") return BinaryResolutionMode::SystemPath;
        if (text == "custom") return BinaryResolutionMode::CustomPath;
        return std::nullopt;
    }

    enum class PluginInstallStatus
    {
        NotInstalled,
        InstalledManaged,
        DetectedInSystem,
        CustomConfigured,
        MissingBinary,
        MissingRuntime,
        Error
    };

    [[nodiscard]] constexpr std::string_view toCode(const PluginInstallStatus status) noexcept
    {
        switch (status)
        {
        case PluginInstallStatus::NotInstalled: return "not_installed";
        case PluginInstallStatus::InstalledManaged: return "installed_managed";
        case PluginInstallStatus::DetectedInSystem: return "detected_in_system";
        case PluginInstallStatus::CustomConfigured: return "custom_configured";
        case PluginInstallStatus::MissingBinary: return "missing_binary";
        case PluginInstallStatus::MissingRuntime: return "missing_runtime";
        case PluginInstallStatus::Error: return "error";
        }
        return "not_installed";
    }

    enum class PlatformTarget
    {
        WindowsX64,
        WindowsArm64,
        LinuxX64,
        LinuxArm64,
        MacOsX64,
        MacOsArm64,
        /// Platform-independent asset (e.g. a script run by an interpreter), valid on every platform.
        Any,
        Unsupported
    };

    [[nodiscard]] constexpr PlatformTarget currentPlatformTarget() noexcept
    {
#if defined(_WIN32) && (defined(_M_X64) || defined(__x86_64__))
        return PlatformTarget::WindowsX64;
#elif defined(_WIN32) && (defined(_M_ARM64) || defined(__aarch64__))
        return PlatformTarget::WindowsArm64;
#elif defined(__linux__) && defined(__x86_64__)
        return PlatformTarget::LinuxX64;
#elif defined(__linux__) && (defined(__aarch64__) || defined(_M_ARM64))
        return PlatformTarget::LinuxArm64;
#elif defined(__APPLE__) && defined(__x86_64__)
        return PlatformTarget::MacOsX64;
#elif defined(__APPLE__) && defined(__aarch64__)
        return PlatformTarget::MacOsArm64;
#else
        return PlatformTarget::Unsupported;
#endif
    }

    [[nodiscard]] constexpr std::string_view toCode(const PlatformTarget platform) noexcept
    {
        switch (platform)
        {
        case PlatformTarget::WindowsX64: return "windows-x64";
        case PlatformTarget::WindowsArm64: return "windows-arm64";
        case PlatformTarget::LinuxX64: return "linux-x64";
        case PlatformTarget::LinuxArm64: return "linux-arm64";
        case PlatformTarget::MacOsX64: return "macos-x64";
        case PlatformTarget::MacOsArm64: return "macos-arm64";
        case PlatformTarget::Any: return "any";
        case PlatformTarget::Unsupported: return "unsupported";
        }
        return "unsupported";
    }

    enum class ArchiveKind
    {
        RawExecutable,
        TarGz,
        Zip
    };

    [[nodiscard]] constexpr std::string_view toCode(const ArchiveKind kind) noexcept
    {
        switch (kind)
        {
        case ArchiveKind::RawExecutable: return "raw";
        case ArchiveKind::TarGz: return "tar.gz";
        case ArchiveKind::Zip: return "zip";
        }
        return "raw";
    }

    struct PluginReleaseAsset
    {
        PlatformTarget platform = PlatformTarget::Unsupported;
        std::string downloadUrl;
        std::string sha256Hex; // lowercase 64-char hex SHA-256 digest
        ArchiveKind archiveKind = ArchiveKind::RawExecutable;
        std::string binaryRelativePathInArchive; // single file path inside archive (empty for RawExecutable)
        std::uint64_t expectedSizeBytes = 0;

        [[nodiscard]] bool operator==(const PluginReleaseAsset&) const = default;
    };

    struct PluginDescriptor
    {
        std::string id;
        std::string displayName;
        std::string summary;
        std::string homepageUrl;
        std::string license;
        PluginOrigin origin = PluginOrigin::Official;
        PluginCapability capability = PluginCapability::CodeStats;
        PluginRuntime runtime = PluginRuntime::Native;
        /// Minimum interpreter version ("major.minor") when `runtime` is not Native.
        std::string minRuntimeVersion;
        std::string executableBaseName;
        std::string latestVersion;
        std::vector<PluginReleaseAsset> releaseAssets;

        /// The asset built for `target`, else a platform-independent (`Any`) asset.
        [[nodiscard]] std::optional<PluginReleaseAsset> findAssetFor(const PlatformTarget target) const
        {
            for (const auto& asset : releaseAssets)
            {
                if (asset.platform == target)
                {
                    return asset;
                }
            }
            for (const auto& asset : releaseAssets)
            {
                if (asset.platform == PlatformTarget::Any)
                {
                    return asset;
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] bool operator==(const PluginDescriptor&) const = default;
    };

    struct PluginUserConfig
    {
        bool enabled = false;
        BinaryResolutionMode binaryMode = BinaryResolutionMode::Managed;
        std::string customBinaryPath;   // UTF-8 path
        std::string managedVersion;     // version installed under GitFlux's managed plugin root
        std::string managedBinaryPath;  // UTF-8 absolute path to managed binary
        std::map<std::string, std::string, std::less<>> options;

        [[nodiscard]] bool operator==(const PluginUserConfig&) const = default;
    };

    struct PluginState
    {
        PluginDescriptor descriptor;
        PluginUserConfig config;
        PluginInstallStatus status = PluginInstallStatus::NotInstalled;
        bool hasPrebuiltForCurrentPlatform = false;
        std::filesystem::path resolvedBinaryPath;
        std::filesystem::path detectedSystemPath;
        std::string detectedVersion;
        std::string lastError;
        /// Interpreter that runs the plugin when its runtime is not Native (empty otherwise).
        std::filesystem::path runtimeInterpreterPath;
        /// Arguments placed before the script path (e.g. `-3` for the Windows `py` launcher).
        std::vector<std::string> runtimeInterpreterArguments;
        std::string runtimeVersion;

        [[nodiscard]] bool isReady() const noexcept
        {
            return status == PluginInstallStatus::InstalledManaged
                || status == PluginInstallStatus::DetectedInSystem
                || status == PluginInstallStatus::CustomConfigured;
        }
    };

    enum class PluginErrorCode
    {
        NotFound,
        ThirdPartyPluginsDisabled,
        UnsupportedPlatform,
        PluginDisabled,
        BinaryNotFound,
        InvalidCustomPath,
        InvalidArgument,
        ChecksumMismatch,
        NetworkError,
        ExtractionError,
        ExecutionFailed,
        ParseError,
        Cancelled,
        StorageError
    };

    /// How to launch a ready plugin: `executable prefixArguments... <plugin arguments>`.
    /// For a script plugin the executable is the interpreter and the script path ends `prefixArguments`.
    struct PluginLaunchSpec
    {
        std::filesystem::path executable;
        std::vector<std::string> prefixArguments;

        [[nodiscard]] bool operator==(const PluginLaunchSpec&) const = default;
    };

    struct PluginError
    {
        PluginErrorCode code = PluginErrorCode::ExecutionFailed;
        std::string message;
    };
} // namespace gf::plugins::bo
