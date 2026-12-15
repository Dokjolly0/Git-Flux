#pragma once

#include "desktop/i18n/lazy_text.hpp"

#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <thread>

namespace gf::ai::ports
{
    class IHttpTransport;
}

namespace gf::infra::security
{
    class CryptoVault;
}

namespace gf::desktop
{
    class SettingsViewModel;

    /// Settings > AI > Provider: the API key and "Test connection". Endpoint and model are SettingsViewModel's.
    ///
    /// The key is encrypted with CryptoVault on a worker (the key derivation is slow by design) and stored only in
    /// encrypted form, bound to the current base URL. It never comes back to QML. Nothing here runs at startup:
    /// the vault and the network are used only on the user's click.
    class AiProviderViewModel final : public QObject
    {
        Q_OBJECT

        Q_PROPERTY(bool isBusy READ isBusy NOTIFY stateChanged)
        /// Outcome of the last action, translated; empty when there is none.
        Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
        Q_PROPERTY(bool statusOk READ statusOk NOTIFY stateChanged)

    public:
        AiProviderViewModel(SettingsViewModel& settings, infra::security::CryptoVault& vault, ai::ports::IHttpTransport& transport,
                            QObject* parent = nullptr);
        ~AiProviderViewModel() override;

        AiProviderViewModel(const AiProviderViewModel&) = delete;
        AiProviderViewModel& operator=(const AiProviderViewModel&) = delete;

        [[nodiscard]] bool isBusy() const noexcept { return m_busy; }
        [[nodiscard]] QString statusText() const { return m_statusText.text(); }
        [[nodiscard]] bool statusOk() const noexcept { return m_statusOk; }

        /// Encrypts and stores `key` for the current base URL. Returns false when it cannot start.
        Q_INVOKABLE bool saveKey(const QString& key);
        Q_INVOKABLE bool removeKey();
        /// Sends a fixed question with no repository data to the endpoint (it may have a cost).
        Q_INVOKABLE bool testConnection();
        Q_INVOKABLE void clearStatus();
        /// The language changed: the status is translated on read, so notifying is enough.
        void retranslate() { emit stateChanged(); }

    signals:
        void stateChanged();

    private:
        void finish(std::uint64_t generation, bool ok, LazyText text);
        void stopWorker();

        SettingsViewModel& m_settings;
        infra::security::CryptoVault& m_vault;
        ai::ports::IHttpTransport& m_transport;
        bool m_busy = false;
        LazyText m_statusText;
        bool m_statusOk = false;
        std::atomic<std::uint64_t> m_generation{0};
        std::jthread m_worker;
    };
} // namespace gf::desktop
