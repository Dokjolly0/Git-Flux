#include "desktop/viewmodels/ai_provider_viewmodel.hpp"

#include "core/modules/ai/bl/commit_message_generator.hpp"
#include "desktop/services/ai_provider_messages.hpp"
#include "desktop/services/ai_secret_codec.hpp"
#include "desktop/viewmodels/settings_viewmodel.hpp"
#include "infrastructure/security/crypto_vault.hpp"

#include <QMetaObject>
#include <QPointer>

namespace gf::desktop
{
    AiProviderViewModel::AiProviderViewModel(SettingsViewModel& settings, infra::security::CryptoVault& vault,
                                             ai::ports::IHttpTransport& transport, QObject* parent)
        : QObject(parent), m_settings(settings), m_vault(vault), m_transport(transport)
    {
        // A new URL or model makes the last test result meaningless
        connect(&m_settings, &SettingsViewModel::aiProviderChanged, this, [this]()
        {
            if (!m_busy) clearStatus();
        });
    }

    AiProviderViewModel::~AiProviderViewModel()
    {
        stopWorker();
    }

    void AiProviderViewModel::stopWorker()
    {
        m_generation.fetch_add(1, std::memory_order_acq_rel);
        if (m_worker.joinable())
        {
            m_worker.request_stop();
            m_worker.join();
        }
    }

    void AiProviderViewModel::clearStatus()
    {
        if (m_statusText.isEmpty()) return;
        m_statusText.clear();
        m_statusOk = false;
        emit stateChanged();
    }

    void AiProviderViewModel::finish(const std::uint64_t generation, const bool ok, LazyText text)
    {
        if (generation != m_generation.load(std::memory_order_acquire)) return;
        m_busy = false;
        m_statusOk = ok;
        m_statusText = std::move(text);
        emit stateChanged();
    }

    bool AiProviderViewModel::saveKey(const QString& key)
    {
        const std::string plain = key.trimmed().toStdString();
        if (m_busy || plain.empty() || m_settings.aiProvider().baseUrl.empty()) return false;
        stopWorker();
        m_busy = true;
        m_statusText.clear();
        emit stateChanged();
        const std::uint64_t generation = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        const std::string destination = m_settings.aiProvider().baseUrl;
        QPointer<AiProviderViewModel> self(this);
        m_worker = std::jthread([this, self, plain, destination, generation](std::stop_token)
        {
            auto encrypted = m_vault.encrypt(plain);
            QMetaObject::invokeMethod(
                self,
                [self, generation, destination, encrypted = std::move(encrypted)]()
                {
                    if (!self) return;
                    if (!encrypted)
                    {
                        self->finish(generation, false, [] { return tr("The key could not be encrypted, so it was not saved."); });
                        return;
                    }
                    // The URL changed while encrypting: the key was entered for the old one
                    if (self->m_settings.aiProvider().baseUrl != destination)
                    {
                        self->finish(generation, false, [] { return tr("The endpoint URL changed: enter the key again."); });
                        return;
                    }
                    const bool saved = self->m_settings.setAiProviderEncryptedKey(encodeAiSecret(*encrypted));
                    self->finish(generation, saved, [saved]
                    {
                        return saved ? tr("API key saved, encrypted, for this URL.") : tr("The key could not be saved.");
                    });
                },
                Qt::QueuedConnection);
        });
        return true;
    }

    bool AiProviderViewModel::removeKey()
    {
        if (m_busy) return false;
        const bool removed = m_settings.removeAiProviderKey();
        m_statusOk = removed;
        m_statusText = [removed] { return removed ? tr("API key removed.") : tr("The key could not be removed."); };
        emit stateChanged();
        return removed;
    }

    bool AiProviderViewModel::testConnection()
    {
        if (m_busy || !m_settings.aiEnabled()) return false;
        stopWorker();
        m_busy = true;
        m_statusText.clear();
        emit stateChanged();
        const std::uint64_t generation = m_generation.fetch_add(1, std::memory_order_acq_rel) + 1;
        const auto preferences = m_settings.aiPreferences();
        const auto provider = m_settings.aiProvider();
        QPointer<AiProviderViewModel> self(this);
        m_worker = std::jthread([this, self, preferences, provider, generation](const std::stop_token stopToken)
        {
            std::string apiKey;
            bool keyUnreadable = false;
            if (provider.hasKey())
            {
                const auto secret = decodeAiSecret(provider.encryptedKey);
                auto plain = secret ? m_vault.decrypt(*secret) : std::unexpected(std::string("invalid"));
                if (plain) apiKey = std::move(*plain);
                else keyUnreadable = true;
            }
            std::expected<void, ai::bo::ProviderError> result;
            if (!keyUnreadable)
            {
                result = ai::bl::CommitMessageGenerator(m_transport).testConnection(preferences, provider, apiKey, stopToken);
            }
            QMetaObject::invokeMethod(
                self,
                [self, generation, keyUnreadable, result = std::move(result)]()
                {
                    if (!self) return;
                    if (keyUnreadable) self->finish(generation, false, [] { return tr("The saved API key cannot be read. Enter it again."); });
                    else if (result) self->finish(generation, true, [] { return tr("The endpoint answered."); });
                    else self->finish(generation, false, [error = result.error()] { return aiProviderErrorText(error); });
                },
                Qt::QueuedConnection);
        });
        return true;
    }
} // namespace gf::desktop
