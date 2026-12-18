#pragma once

#include "core/modules/ai/bo/local_engine_catalog.hpp"
#include "core/modules/plugins/ports/external_process_runner.hpp"

#include <QUrl>

#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <stop_token>

namespace gf::desktop::services
{
    /// Installs the managed local engine (task 7.5b): gf_llm_worker from GitFlux's GitHub releases and GGUF
    /// weights from Hugging Face, both pinned by the compiled-in catalog (ai::bl::LocalEngineCatalog).
    ///
    /// Layout under `root` (the application data folder's "ai"):
    ///   engine/<version>/gf_llm_worker[.exe] + libraries   (the only executable file)
    ///   models/<id>/<file>.gguf                            (data: read/write for the owner, never executable)
    ///   models/.partial/<sha256>.part                      (an interrupted download, resumed with HTTP Range)
    ///   .staging/                                          (temporary, removed on every exit path)
    ///
    /// Every download checks the space first, follows at most 5 redirects, each to an allowed HTTPS host, stops
    /// at the declared size, and is verified (size and SHA-256) before an atomic rename. On any failure the
    /// installed version stays as it was. Calls block: run them off the GUI thread.
    class LocalEngineInstaller
    {
    public:
        struct Progress
        {
            std::uint64_t received = 0; // including bytes resumed from a partial file
            std::uint64_t total = 0;
            bool verifying = false;
        };
        using ProgressCallback = std::function<void(const Progress&)>;
        using UrlPolicy = std::function<bool(const QUrl&)>;
        /// Free bytes on the volume of a folder; nullopt when unknown (the check is then skipped).
        using SpaceProbe = std::function<std::optional<std::uint64_t>(const std::filesystem::path&)>;

        struct Options
        {
            /// Defaults: LocalEngineCatalog::isAllowedModelUrl / isAllowedWorkerUrl. Tests pass loopback.
            UrlPolicy modelUrls;
            UrlPolicy workerUrls;
            SpaceProbe freeSpace;
        };

        /// Space kept free on top of the file itself.
        static constexpr std::uint64_t kSpaceMargin = 256ULL * 1024 * 1024;

        LocalEngineInstaller(std::filesystem::path root, plugins::ports::IExternalProcessRunner& processRunner, Options options = {});

        [[nodiscard]] const std::filesystem::path& root() const noexcept { return m_root; }

        // Models
        [[nodiscard]] std::expected<std::filesystem::path, ai::bo::LocalInstallError>
        installModel(const ai::bo::LocalModel& model, const ProgressCallback& onProgress = {}, std::stop_token stop = {});
        /// The installed file when present with the declared size (its digest was checked when installed).
        [[nodiscard]] std::optional<std::filesystem::path> installedModel(const ai::bo::LocalModel& model) const;
        /// Bytes already downloaded by an interrupted install, resumed by the next one.
        [[nodiscard]] std::uint64_t partialBytes(const ai::bo::LocalModel& model) const;
        /// Removes the model and its partial download.
        [[nodiscard]] std::expected<void, ai::bo::LocalInstallError> removeModel(const ai::bo::LocalModel& model);

        // Worker
        [[nodiscard]] std::expected<std::filesystem::path, ai::bo::LocalInstallError>
        installWorker(const ai::bo::LocalWorkerRelease& release, const ai::bo::LocalWorkerPackage& package,
                      const ProgressCallback& onProgress = {}, std::stop_token stop = {});
        [[nodiscard]] std::optional<std::filesystem::path> installedWorker(const ai::bo::LocalWorkerRelease& release) const;
        /// A worker of another version, installed before the catalog moved on (task 7.9): it still answers, the
        /// newest of them if several. Nullopt when the catalog's own version is the only one or none is installed.
        [[nodiscard]] std::optional<std::filesystem::path> olderWorker(const ai::bo::LocalWorkerRelease& release) const;
        /// Removes every installed worker version.
        [[nodiscard]] std::expected<void, ai::bo::LocalInstallError> removeWorker();

        [[nodiscard]] static std::string workerFileName();
        [[nodiscard]] static std::expected<std::string, ai::bo::LocalInstallError>
        sha256Of(const std::filesystem::path& file, std::stop_token stop = {});

    private:
        [[nodiscard]] std::expected<void, ai::bo::LocalInstallError>
        download(const QUrl& url, const std::filesystem::path& file, std::uint64_t expectedBytes, const UrlPolicy& policy,
                 const ProgressCallback& onProgress, std::stop_token stop) const;
        [[nodiscard]] std::expected<void, ai::bo::LocalInstallError>
        checkSpace(const std::filesystem::path& folder, std::uint64_t needed) const;
        [[nodiscard]] std::expected<void, ai::bo::LocalInstallError>
        extractFlat(plugins::bo::ArchiveKind kind, const std::filesystem::path& archive, const std::filesystem::path& into,
                    std::stop_token stop) const;
        [[nodiscard]] std::filesystem::path partialPath(const ai::bo::LocalModel& model) const;

        std::filesystem::path m_root;
        plugins::ports::IExternalProcessRunner& m_processRunner;
        Options m_options;
    };
} // namespace gf::desktop::services
