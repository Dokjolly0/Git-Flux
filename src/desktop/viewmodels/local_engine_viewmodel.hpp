#pragma once

#include "core/modules/ai/bl/local_commit_generator.hpp"
#include "core/modules/ai/bo/local_engine_catalog.hpp"
#include "desktop/i18n/lazy_text.hpp"

#include <QObject>
#include <QString>
#include <QVariantList>

#include <atomic>
#include <filesystem>
#include <memory>
#include <optional>
#include <thread>

namespace gf::desktop
{
    class SettingsViewModel;
    namespace services
    {
        class LocalEngineInstaller;
    }

    /// The managed local engine in Settings > AI (task 7.5c): worker and model status, install with progress
    /// and cancel, removal, and a custom worker for platforms without a published one. Installs run on a
    /// worker thread; nothing is downloaded or checked until the user asks, except reading the install folder.
    class LocalEngineViewModel final : public QObject
    {
        Q_OBJECT
        /// The catalog has a worker package for this platform.
        Q_PROPERTY(bool managedWorkerAvailable READ managedWorkerAvailable CONSTANT)
        /// "custom" (a path chosen in Settings), "installed", "outdated" (an earlier release, still used: task
        /// 7.9), "missing"
        Q_PROPERTY(QString workerState READ workerState NOTIFY changed)
        Q_PROPERTY(QString workerPath READ workerPath NOTIFY changed)
        /// "installed", "partial" (an interrupted download to resume), "missing"
        Q_PROPERTY(QString modelState READ modelState NOTIFY changed)
        Q_PROPERTY(QString modelName READ modelName NOTIFY changed)
        /// Catalog id of the model in use (the chosen one, or the recommended one).
        Q_PROPERTY(QString modelId READ modelId NOTIFY changed)
        /// The catalog's models (task 7.9): id, name, bytes, memoryBytes, gpuMemoryBytes, recommended,
        /// recommendedWithGpu, installed, suggested (the one for this computer).
        Q_PROPERTY(QVariantList models READ models NOTIFY changed)
        /// The model suggested for this computer (task 7.9): the largest that fits the probed GPU, the default one
        /// otherwise. Shown only; the user's choice stays.
        Q_PROPERTY(QString suggestedModelId READ suggestedModelId NOTIFY changed)
        /// The probed GPU's name, "cpu" without one, or "" before a probe or with a worker that does not know it.
        Q_PROPERTY(QString probedDevice READ probedDevice NOTIFY changed)
        Q_PROPERTY(qint64 probedFreeBytes READ probedFreeBytes NOTIFY changed)
        Q_PROPERTY(QString modelLicense READ modelLicense NOTIFY changed)
        Q_PROPERTY(qint64 modelBytes READ modelBytes NOTIFY changed)
        Q_PROPERTY(qint64 modelMemoryBytes READ modelMemoryBytes NOTIFY changed)
        Q_PROPERTY(qint64 partialBytes READ partialBytes NOTIFY changed)
        /// "" or "worker" / "model" while an install runs.
        Q_PROPERTY(QString installing READ installing NOTIFY changed)
        Q_PROPERTY(bool verifying READ verifying NOTIFY changed)
        Q_PROPERTY(qint64 receivedBytes READ receivedBytes NOTIFY changed)
        Q_PROPERTY(qint64 totalBytes READ totalBytes NOTIFY changed)
        Q_PROPERTY(QString error READ error NOTIFY changed)
        /// Worker and model are present: the preview can generate locally.
        Q_PROPERTY(bool ready READ ready NOTIFY changed)
        /// The device of the last local answer in this session (task 7.9): a GPU's name, "cpu", or "" before any.
        Q_PROPERTY(QString lastDevice READ lastDevice NOTIFY changed)
        /// A GPU run failed in this session and Automatic now uses the processor.
        Q_PROPERTY(bool gpuFailed READ gpuFailed NOTIFY changed)

    public:
        struct Setup
        {
            std::filesystem::path worker;
            std::filesystem::path modelPath;
            ai::bo::LocalModel model;
            ai::bo::LocalGpuMode gpu = ai::bo::LocalGpuMode::Auto;
        };

        LocalEngineViewModel(SettingsViewModel& settings, services::LocalEngineInstaller& installer, QObject* parent = nullptr);
        ~LocalEngineViewModel() override;

        LocalEngineViewModel(const LocalEngineViewModel&) = delete;
        LocalEngineViewModel& operator=(const LocalEngineViewModel&) = delete;

        [[nodiscard]] bool managedWorkerAvailable() const;
        [[nodiscard]] QString workerState() const;
        [[nodiscard]] QString workerPath() const;
        [[nodiscard]] QString modelState() const;
        [[nodiscard]] QString modelName() const;
        [[nodiscard]] QString modelId() const { return QString::fromStdString(model().id); }
        [[nodiscard]] QVariantList models() const;
        [[nodiscard]] QString suggestedModelId() const;
        [[nodiscard]] QString probedDevice() const;
        [[nodiscard]] qint64 probedFreeBytes() const;
        [[nodiscard]] QString modelLicense() const;
        [[nodiscard]] qint64 modelBytes() const;
        [[nodiscard]] qint64 modelMemoryBytes() const;
        [[nodiscard]] qint64 partialBytes() const;
        [[nodiscard]] QString installing() const { return m_installing; }
        [[nodiscard]] bool verifying() const noexcept { return m_verifying; }
        [[nodiscard]] qint64 receivedBytes() const noexcept { return m_received; }
        [[nodiscard]] qint64 totalBytes() const noexcept { return m_total; }
        [[nodiscard]] QString error() const { return m_error.text(); }
        [[nodiscard]] bool ready() const { return setup().has_value(); }
        [[nodiscard]] QString lastDevice() const;
        [[nodiscard]] bool gpuFailed() const;

        /// Shared with every local run of the session: the device used and a GPU failure.
        [[nodiscard]] std::shared_ptr<ai::bl::LocalDeviceState> deviceState() const { return m_device; }
        /// A local run ended: shows the device it used.
        void noteDeviceUsed() { emit changed(); }

        /// Worker and model to run, checked on disk now; nullopt when either is missing.
        [[nodiscard]] std::optional<Setup> setup() const;
        [[nodiscard]] ai::bo::LocalModel model() const;

        /// Uses another model of the catalog; its file is downloaded separately and the other one is kept.
        Q_INVOKABLE bool chooseModel(const QString& id);
        Q_INVOKABLE bool installWorker();
        Q_INVOKABLE bool installModel();
        /// Stops the running install. A model download keeps its partial file and resumes next time.
        Q_INVOKABLE void cancelInstall();
        Q_INVOKABLE bool removeWorker();
        Q_INVOKABLE bool removeModel();
        /// Reads the install folder again (after the folder changed outside the view model).
        Q_INVOKABLE void refresh();
        /// Runs the probes of probeDevice(); without one, nothing is suggested beyond the default model.
        void setRunner(ai::ports::ILocalEngineRunner* runner) noexcept { m_runner = runner; }
        /// Asks the worker for its GPU and free memory, off the UI thread (about 0.2 s), for the suggested model.
        /// Again after a worker install; nothing runs with AI off, without a worker, or while a probe runs.
        Q_INVOKABLE void probeDevice();
        /// The language changed: the error is translated on read, so notifying is enough.
        void retranslate() { emit changed(); }

    signals:
        void changed();

    private:
        template <typename Install>
        bool start(const QString& what, Install install);
        void stopInstall();
        void stopProbe();
        [[nodiscard]] std::optional<std::filesystem::path> workerFile() const;

        SettingsViewModel& m_settings;
        services::LocalEngineInstaller& m_installer;
        QString m_installing;
        bool m_verifying = false;
        qint64 m_received = 0;
        qint64 m_total = 0;
        LazyText m_error;
        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_worker;
        std::shared_ptr<ai::bl::LocalDeviceState> m_device = std::make_shared<ai::bl::LocalDeviceState>();
        ai::ports::ILocalEngineRunner* m_runner = nullptr;
        std::optional<ai::bl::LocalDeviceProbe> m_probe;
        bool m_probing = false;
        std::uint64_t m_probeGeneration = 0;
        std::jthread m_probeThread;
    };
} // namespace gf::desktop
