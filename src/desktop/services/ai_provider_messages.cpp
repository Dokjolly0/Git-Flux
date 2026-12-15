#include "desktop/services/ai_provider_messages.hpp"

#include "desktop/i18n/core_message_translator.hpp"

#include <QCoreApplication>

namespace gf::desktop
{
    QString aiProviderErrorText(const ai::bo::ProviderError& error)
    {
        using Kind = ai::bo::ProviderError::Kind;
        QString text;
        switch (error.kind)
        {
        case Kind::NotAllowed: text = QCoreApplication::translate("AiProviderMessages", "Sending is not allowed for this repository."); break;
        case Kind::NotConfigured:
            if (error.detail == "key")
                return QCoreApplication::translate("AiProviderMessages", "This provider needs an API key: save one in Settings > AI.");
            if (error.detail == "model id")
                return QCoreApplication::translate("AiProviderMessages", "The model id contains characters this provider does not accept.");
            text = QCoreApplication::translate("AiProviderMessages", "Set the endpoint URL and the model in Settings > AI.");
            break;
        case Kind::InvalidEndpoint:
            return QCoreApplication::translate("AiProviderMessages", "The endpoint URL is not valid: %1").arg(translateCoreMessage(error.detail));
        case Kind::InsecureEndpoint:
            text = QCoreApplication::translate("AiProviderMessages", "Use https://. Plain http:// is accepted only on this computer.");
            break;
        case Kind::SecretsBlocked: text = QCoreApplication::translate("AiProviderMessages", "The secret check does not allow this content to be sent."); break;
        case Kind::NotApproved: text = QCoreApplication::translate("AiProviderMessages", "The content changed after your approval. Review it and confirm again."); break;
        case Kind::Unauthorized: text = QCoreApplication::translate("AiProviderMessages", "The provider refused the API key."); break;
        case Kind::NotFound: text = QCoreApplication::translate("AiProviderMessages", "The provider does not know this URL or model."); break;
        case Kind::RateLimited: text = QCoreApplication::translate("AiProviderMessages", "The provider's rate limit or quota was reached. Try again later."); break;
        case Kind::ServerError: text = QCoreApplication::translate("AiProviderMessages", "The provider had an internal error."); break;
        case Kind::BadRequest: text = QCoreApplication::translate("AiProviderMessages", "The provider rejected the request."); break;
        case Kind::Timeout: text = QCoreApplication::translate("AiProviderMessages", "The provider did not answer in time."); break;
        case Kind::Network: text = QCoreApplication::translate("AiProviderMessages", "The provider could not be reached."); break;
        case Kind::Redirect: text = QCoreApplication::translate("AiProviderMessages", "The endpoint answered with a redirect, which GitFlux does not follow. Use the final URL."); break;
        case Kind::MalformedResponse: text = QCoreApplication::translate("AiProviderMessages", "The provider's answer could not be read."); break;
        case Kind::EmptyAnswer: text = QCoreApplication::translate("AiProviderMessages", "The model gave no usable message."); break;
        case Kind::Truncated: text = QCoreApplication::translate("AiProviderMessages", "The answer was cut off at the output limit before the message was complete."); break;
        case Kind::Refused: text = QCoreApplication::translate("AiProviderMessages", "The provider's safety filters declined the request."); break;
        case Kind::Cancelled: return {};
        }
        if (error.httpStatus > 0 && error.httpStatus != 200) text += QStringLiteral(" (HTTP %1)").arg(error.httpStatus);
        if (!error.detail.empty() && error.kind != Kind::Network)
        {
            text += QStringLiteral(" ") + QString::fromStdString(error.detail);
        }
        else if (error.kind == Kind::Network && !error.detail.empty())
        {
            text += QStringLiteral(" (") + translateCoreMessage(error.detail) + QStringLiteral(")");
        }
        return text;
    }
} // namespace gf::desktop
