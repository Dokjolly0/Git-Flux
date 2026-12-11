#pragma once

#include "core/modules/plugins/ports/external_process_runner.hpp"
#include "core/modules/plugins/ports/secret_scanner_provider.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace gf::plugins::bl
{
    /// Adapter invoking `gitleaks` (v8.20+/v8.30+ CLI: `gitleaks dir`, `gitleaks git --staged`, `gitleaks git`).
    class GitleaksSecretScannerAdapter final : public ports::ISecretScannerProvider
    {
    public:
        explicit GitleaksSecretScannerAdapter(ports::IExternalProcessRunner& processRunner) noexcept;

        [[nodiscard]] std::string_view pluginId() const noexcept override { return bo::kGitleaksPluginId; }

        [[nodiscard]] std::expected<std::string, bo::PluginError>
        detectVersion(const std::filesystem::path& binaryPath, std::stop_token stopToken = {}) const override;

        [[nodiscard]] std::expected<bo::SecretScanReport, bo::PluginError>
        scanRepository(const std::filesystem::path& binaryPath,
                       const std::filesystem::path& repositoryPath,
                       const bo::SecretScanOptions& options,
                       std::stop_token stopToken = {},
                       bo::SecretScanProgressCallback onProgress = {}) const override;

        [[nodiscard]] static std::expected<std::vector<std::string>, bo::PluginError>
        buildArguments(const std::filesystem::path& repositoryPath,
                       const std::filesystem::path& reportFilePath,
                       const bo::SecretScanOptions& options,
                       const std::filesystem::path& configFilePath = {});

        [[nodiscard]] static std::string buildGitIgnoreConfigToml(const std::filesystem::path& repositoryPath,
                                                                  const std::vector<std::string>& ignoredRelativePaths);

        [[nodiscard]] static std::string sanitizeProgressLine(std::string_view rawLine);

        [[nodiscard]] static int computeGoMaxProcs(int requestedThreads) noexcept;

        [[nodiscard]] static std::string parseVersionOutput(std::string_view stdOut);

    private:
        [[nodiscard]] std::vector<std::string> resolveIgnoredPaths(const std::filesystem::path& repositoryPath,
                                                                   std::stop_token stopToken) const;

        ports::IExternalProcessRunner& processRunner_;
    };
} // namespace gf::plugins::bl
