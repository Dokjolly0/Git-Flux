#include "desktop/viewmodels/local_engine_viewmodel.hpp"

#include "core/modules/ai/bl/local_context_planner.hpp"
#include "core/modules/ai/bl/local_engine_catalog.hpp"
#include "core/shared/utf8_path.hpp"
#include "desktop/services/local_engine_installer.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"

#include <QPointer>
#include <QVariantMap>

#include <system_error>

namespace gf::desktop
{
    namespace
    {
        using ai::bo::LocalInstallError;
        using ai::bo::LocalInstallErrorKind;
        using Catalog = ai::bl::LocalEngineCatalog;

        QString installErrorText(const LocalInstallError& error)
        {
            switch (error.kind)
            {
            case LocalInstallErrorKind::Unavailable:
                return LocalEngineViewModel::tr("No managed worker is published for this system yet. Choose a gf_llm_worker file.");
            case LocalInstallErrorKind::InvalidCatalog:
                return LocalEngineViewModel::tr("This catalog entry cannot be used.");
            case LocalInstallErrorKind::NotEnoughSpace:
                return LocalEngineViewModel::tr("Not enough free disk space.");
            case LocalInstallErrorKind::Network:
                return LocalEngineViewModel::tr("The download failed. Try again: it resumes where it stopped.");
            case LocalInstallErrorKind::TooLarge:
            case LocalInstallErrorKind::ChecksumMismatch:
                return LocalEngineViewModel::tr("The downloaded file does not match the expected one and was deleted.");
            case LocalInstallErrorKind::UnsafeArchive:
                return LocalEngineViewModel::tr("The downloaded package is not valid and was not installed.");
            case LocalInstallErrorKind::Io:
                return LocalEngineViewModel::tr("The file cannot be written to disk.");
            case LocalInstallErrorKind::Cancelled:
                return {};
            }
            return {};
        }
    } // namespace

    LocalEngineViewModel::LocalEngineViewModel(SettingsViewModel& settings, services::LocalEngineInstaller& installer,
                                               QObject* parent)
        : QObject(parent)
        , m_settings(settings)
        , m_installer(installer)
    {
        connect(&m_settings, &SettingsViewModel::aiLocalChanged, this, [this]()
        {
            // A new choice (GPU mode, model, worker) gives the GPU another chance
            {
                const std::scoped_lock lock(m_device->mutex);
                m_device->gpuFailed = false;
            }
            emit changed();
        });
        // AI off stops a running download (the partial file is kept for a later resume)
        connect(&m_settings, &SettingsViewModel::aiEnabledChanged, this, [this](const bool enabled)
        {
            if (!enabled) cancelInstall();
        });
    }

    LocalEngineViewModel::~LocalEngineViewModel()
    {
        stopInstall();
        stopProbe();
    }

    bool LocalEngineViewModel::managedWorkerAvailable() const
    {
        return Catalog::workerFor(plugins::bo::currentPlatformTarget()).has_value();
    }

    QString LocalEngineViewModel::workerState() const
    {
        if (!m_settings.aiLocal().workerPath.empty()) return QStringLiteral("custom");
        if (m_installer.installedWorker(Catalog::worker())) return QStringLiteral("installed");
        // An earlier release still answers (on the processor, for a v1): it is used until the update
        return m_installer.olderWorker(Catalog::worker()) ? QStringLiteral("outdated") : QStringLiteral("missing");
    }

    QString LocalEngineViewModel::workerPath() const
    {
        if (!m_settings.aiLocal().workerPath.empty()) return QString::fromStdString(m_settings.aiLocal().workerPath);
        auto installed = m_installer.installedWorker(Catalog::worker());
        if (!installed) installed = m_installer.olderWorker(Catalog::worker());
        return installed ? QString::fromStdString(core::pathToUtf8(*installed)) : QString();
    }

    ai::bo::LocalModel LocalEngineViewModel::model() const
    {
        const auto chosen = Catalog::findModel(m_settings.aiLocal().modelId);
        return chosen ? *chosen : Catalog::recommendedModel();
    }

    QString LocalEngineViewModel::modelState() const
    {
        const auto current = model();
        if (m_installer.installedModel(current)) return QStringLiteral("installed");
        return m_installer.partialBytes(current) > 0 ? QStringLiteral("partial") : QStringLiteral("missing");
    }

    QString LocalEngineViewModel::modelName() const
    {
        const auto current = model();
        return QStringLiteral("%1 %2").arg(QString::fromStdString(current.displayName), QString::fromStdString(current.quantization));
    }

    QString LocalEngineViewModel::modelLicense() const
    {
        return QString::fromStdString(model().license);
    }

    qint64 LocalEngineViewModel::modelBytes() const
    {
        return static_cast<qint64>(model().artifact.bytes);
    }

    qint64 LocalEngineViewModel::modelMemoryBytes() const
    {
        return static_cast<qint64>(model().peakMemoryBytes);
    }

    qint64 LocalEngineViewModel::partialBytes() const
    {
        return static_cast<qint64>(m_installer.partialBytes(model()));
    }

    std::optional<std::filesystem::path> LocalEngineViewModel::workerFile() const
    {
        if (!m_settings.aiLocal().workerPath.empty())
        {
            auto worker = core::utf8ToPath(m_settings.aiLocal().workerPath);
            std::error_code ec;
            if (!std::filesystem::is_regular_file(worker, ec)) return std::nullopt;
            return worker;
        }
        if (auto installed = m_installer.installedWorker(Catalog::worker())) return installed;
        return m_installer.olderWorker(Catalog::worker()); // the protocol is the same: it answers until the update
    }

    std::optional<LocalEngineViewModel::Setup> LocalEngineViewModel::setup() const
    {
        auto file = workerFile();
        if (!file) return std::nullopt;
        std::filesystem::path worker = std::move(*file);
        const auto current = model();
        const auto modelPath = m_installer.installedModel(current);
        if (!modelPath) return std::nullopt;
        return Setup{.worker = std::move(worker), .modelPath = *modelPath, .model = current, .gpu = m_settings.aiLocal().gpu};
    }

    QVariantList LocalEngineViewModel::models() const
    {
        const QString suggested = suggestedModelId();
        QVariantList list;
        for (const auto& entry : Catalog::models())
        {
            list.push_back(QVariantMap{
                {QStringLiteral("id"), QString::fromStdString(entry.id)},
                {QStringLiteral("name"), QString::fromStdString(entry.displayName)},
                {QStringLiteral("bytes"), static_cast<qint64>(entry.artifact.bytes)},
                {QStringLiteral("memoryBytes"), static_cast<qint64>(entry.peakMemoryBytes)},
                {QStringLiteral("gpuMemoryBytes"), static_cast<qint64>(entry.gpuMemoryBytes)},
                {QStringLiteral("recommended"), entry.recommended},
                {QStringLiteral("recommendedWithGpu"), entry.recommendedWithGpu},
                {QStringLiteral("installed"), m_installer.installedModel(entry).has_value()},
                {QStringLiteral("suggested"), QString::fromStdString(entry.id) == suggested},
            });
        }
        return list;
    }

    QString LocalEngineViewModel::suggestedModelId() const
    {
        return QString::fromStdString(ai::bl::LocalContextPlanner::suggestedModel(Catalog::models(), m_settings.aiLocal().gpu, m_probe).id);
    }

    QString LocalEngineViewModel::probedDevice() const
    {
        return m_probe ? QString::fromStdString(m_probe->device) : QString();
    }

    qint64 LocalEngineViewModel::probedFreeBytes() const
    {
        return m_probe ? static_cast<qint64>(m_probe->gpuFreeBytes) : 0;
    }

    void LocalEngineViewModel::probeDevice()
    {
        if (m_runner == nullptr || m_probing || !m_settings.aiEnabled()) return;
        auto worker = workerFile();
        if (!worker) return;
        stopProbe();
        m_probing = true;
        const std::uint64_t generation = ++m_probeGeneration;
        QPointer<LocalEngineViewModel> self(this);
        // Automatic: the hardware is probed even with Processor only, which suggestedModelId() applies on read
        m_probeThread = std::jthread([self, generation, runner = m_runner, worker = std::move(*worker)](const std::stop_token stop)
        {
            auto probe = ai::bl::LocalCommitGenerator(*runner).probe(worker, ai::bo::LocalGpuMode::Auto, stop);
            QMetaObject::invokeMethod(
                self,
                [self, generation, probe = std::move(probe)]()
                {
                    if (!self || generation != self->m_probeGeneration) return;
                    self->m_probing = false;
                    self->m_probe = probe;
                    emit self->changed();
                },
                Qt::QueuedConnection);
        });
    }

    void LocalEngineViewModel::stopProbe()
    {
        ++m_probeGeneration;
        m_probing = false;
        if (m_probeThread.joinable())
        {
            m_probeThread.request_stop();
            m_probeThread.join();
        }
    }

    bool LocalEngineViewModel::chooseModel(const QString& id)
    {
        if (!m_installing.isEmpty()) return false; // a download writes the current model's file
        const auto entry = Catalog::findModel(id.toStdString());
        if (!entry) return false;
        // The recommended model is the default: no key for it
        return m_settings.setAiLocalModel(entry->recommended ? QString() : id);
    }

    QString LocalEngineViewModel::lastDevice() const
    {
        const std::scoped_lock lock(m_device->mutex);
        return QString::fromStdString(m_device->lastDevice);
    }

    bool LocalEngineViewModel::gpuFailed() const
    {
        const std::scoped_lock lock(m_device->mutex);
        return m_device->gpuFailed;
    }

    template <typename Install>
    bool LocalEngineViewModel::start(const QString& what, Install install)
    {
        if (!m_installing.isEmpty()) return false;
        stopInstall();
        m_installing = what;
        m_verifying = false;
        m_received = 0;
        m_total = 0;
        m_error.clear();
        emit changed();

        const std::uint64_t generation = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        QPointer<LocalEngineViewModel> self(this);
        m_worker = std::jthread([self, generation, what, install = std::move(install)](const std::stop_token stop)
        {
            const auto onProgress = [self, generation](const services::LocalEngineInstaller::Progress& progress)
            {
                QMetaObject::invokeMethod(
                    self,
                    [self, generation, progress]()
                    {
                        if (!self || generation != self->m_generation.load(std::memory_order_acquire)) return;
                        self->m_received = static_cast<qint64>(progress.received);
                        self->m_total = static_cast<qint64>(progress.total);
                        self->m_verifying = progress.verifying;
                        emit self->changed();
                    },
                    Qt::QueuedConnection);
            };
            const auto result = install(onProgress, stop);
            QMetaObject::invokeMethod(
                self,
                [self, generation, what, result]()
                {
                    if (!self || generation != self->m_generation.load(std::memory_order_acquire)) return;
                    self->m_installing.clear();
                    self->m_verifying = false;
                    if (result) self->m_error.clear();
                    else self->m_error = [error = result.error()] { return installErrorText(error); };
                    emit self->changed();
                    // A new worker may know the probe: the suggestion follows it
                    if (result && what == QStringLiteral("worker"))
                    {
                        self->m_probe.reset();
                        self->probeDevice();
                    }
                },
                Qt::QueuedConnection);
        });
        return true;
    }

    bool LocalEngineViewModel::installWorker()
    {
        if (!m_settings.aiEnabled()) return false;
        const auto package = Catalog::workerFor(plugins::bo::currentPlatformTarget());
        if (!package)
        {
            m_error = [] { return installErrorText({.kind = LocalInstallErrorKind::Unavailable, .message = {}}); };
            emit changed();
            return false;
        }
        auto& installer = m_installer;
        return start(QStringLiteral("worker"), [&installer, release = Catalog::worker(), package = *package](const auto& progress, std::stop_token stop)
        {
            auto result = installer.installWorker(release, package, progress, stop);
            return result ? std::expected<void, LocalInstallError>{} : std::unexpected(result.error());
        });
    }

    bool LocalEngineViewModel::installModel()
    {
        if (!m_settings.aiEnabled()) return false;
        auto& installer = m_installer;
        return start(QStringLiteral("model"), [&installer, current = model()](const auto& progress, std::stop_token stop)
        {
            auto result = installer.installModel(current, progress, stop);
            return result ? std::expected<void, LocalInstallError>{} : std::unexpected(result.error());
        });
    }

    void LocalEngineViewModel::cancelInstall()
    {
        if (m_installing.isEmpty()) return;
        stopInstall();
        m_installing.clear();
        m_verifying = false;
        emit changed();
    }

    bool LocalEngineViewModel::removeWorker()
    {
        if (!m_installing.isEmpty()) return false;
        const auto removed = m_installer.removeWorker();
        if (removed) m_error.clear();
        else m_error = [error = removed.error()] { return installErrorText(error); };
        emit changed();
        return removed.has_value();
    }

    bool LocalEngineViewModel::removeModel()
    {
        if (!m_installing.isEmpty()) return false;
        const auto removed = m_installer.removeModel(model());
        if (removed) m_error.clear();
        else m_error = [error = removed.error()] { return installErrorText(error); };
        emit changed();
        return removed.has_value();
    }

    void LocalEngineViewModel::refresh()
    {
        emit changed();
    }

    void LocalEngineViewModel::stopInstall()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_worker.joinable())
        {
            m_worker.request_stop();
            m_worker.join();
        }
    }
} // namespace gf::desktop
