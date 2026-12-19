#pragma once

#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/plugin_installer.hpp"

#include <QString>
#include <QUrl>

#include <expected>
#include <filesystem>
#include <functional>

namespace gf::desktop::services
{
    /// Downloads, verifies (HTTPS allowlist + SHA-256), safely extracts (Zip-Slip resistant),
    /// and atomically installs official precompiled plugin binaries under `<pluginsRoot>`.
    class PluginPrebuiltInstaller final : public plugins::ports::IPluginInstaller
    {
    public:
        /// Custom transport hook for deterministic offline unit tests: writes the downloaded payload
        /// into `destinationFile` and reports progress. When unset, uses Qt's QNetworkAccessManager
        /// with strict HTTPS host allowlisting and manual redirect validation.
        using DownloadTransport = std::function<std::expected<void, plugins::bo::PluginError>(
            const QUrl& url,
            const std::filesystem::path& destinationFile,
            std::uint64_t maxBytes,
            const plugins::ports::PluginInstallProgressCallback& onProgress,
            std::stop_token stopToken)>;

        PluginPrebuiltInstaller(std::filesystem::path pluginsRoot,
                                plugins::ports::IExternalProcessRunner& processRunner,
                                DownloadTransport customTransport = {});

        [[nodiscard]] const std::filesystem::path& pluginsRoot() const noexcept { return m_pluginsRoot; }

        [[nodiscard]] std::expected<plugins::ports::PluginInstallResult, plugins::bo::PluginError>
        installPrebuilt(const plugins::bo::PluginDescriptor& descriptor,
                        const plugins::bo::PluginReleaseAsset& asset,
                        plugins::ports::PluginInstallProgressCallback onProgress = {},
                        std::stop_token stopToken = {}) override;

        [[nodiscard]] std::expected<void, plugins::bo::PluginError>
        uninstallManaged(std::string_view pluginId) override;

        /// Security helpers exposed for unit testing.
        [[nodiscard]] static bool isAllowedDownloadUrl(const QUrl& url);
        [[nodiscard]] static bool isSafeArchiveMemberName(std::string_view memberName) noexcept;
        /// The system tar (System32\tar.exe on Windows, which also reads .zip), else tar from PATH; empty if none.
        [[nodiscard]] static std::filesystem::path findSystemTar(const plugins::ports::IExternalProcessRunner& runner);
        [[nodiscard]] static std::expected<std::string, plugins::bo::PluginError>
        computeFileSha256Hex(const std::filesystem::path& filePath);
        [[nodiscard]] static std::vector<std::string> buildTarListArguments(
            plugins::bo::ArchiveKind archiveKind, const std::filesystem::path& archivePath);
        [[nodiscard]] static std::vector<std::string> buildTarExtractArguments(
            plugins::bo::ArchiveKind archiveKind,
            const std::filesystem::path& archivePath,
            const std::filesystem::path& extractDir,
            std::string_view exactMember);

    private:
        [[nodiscard]] std::expected<void, plugins::bo::PluginError>
        downloadWithQt(const QUrl& url,
                       const std::filesystem::path& destinationFile,
                       std::uint64_t maxBytes,
                       const plugins::ports::PluginInstallProgressCallback& onProgress,
                       std::stop_token stopToken) const;

        [[nodiscard]] std::expected<std::filesystem::path, plugins::bo::PluginError>
        extractSingleBinaryFromArchive(plugins::bo::ArchiveKind archiveKind,
                                       const std::filesystem::path& archivePath,
                                       const std::filesystem::path& extractDir,
                                       std::string_view expectedMember,
                                       std::stop_token stopToken) const;

        std::filesystem::path m_pluginsRoot;
        plugins::ports::IExternalProcessRunner& m_processRunner;
        DownloadTransport m_customTransport;
    };
} // namespace gf::desktop::services
