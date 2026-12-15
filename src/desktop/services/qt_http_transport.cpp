#include "desktop/services/qt_http_transport.hpp"

#include <QElapsedTimer>
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace gf::desktop
{
    std::expected<ai::bo::HttpResponse, ai::bo::HttpError>
    QtHttpTransport::post(const ai::bo::HttpRequest& request, const std::stop_token stopToken)
    {
        using ai::bo::HttpError;
        if (stopToken.stop_requested()) return std::unexpected(HttpError{HttpError::Kind::Cancelled, {}});

        const QUrl url(QString::fromStdString(request.url), QUrl::StrictMode);
        if (!url.isValid()) return std::unexpected(HttpError{HttpError::Kind::Network, "Invalid URL"});

        QNetworkAccessManager manager;
        manager.setRedirectPolicy(QNetworkRequest::ManualRedirectPolicy);
        manager.setAutoDeleteReplies(false);

        QNetworkRequest networkRequest(url);
        networkRequest.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        networkRequest.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
        networkRequest.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
        networkRequest.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
        networkRequest.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
        for (const auto& [name, value] : request.headers)
        {
            networkRequest.setRawHeader(QByteArray::fromStdString(name), QByteArray::fromStdString(value));
        }

        std::unique_ptr<QNetworkReply> reply(manager.post(networkRequest, QByteArray::fromStdString(request.body)));
        QByteArray body;
        bool cancelled = false;
        bool timedOut = false;
        bool tooLarge = false;

        QEventLoop loop;
        QObject::connect(reply.get(), &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QObject::connect(reply.get(), &QNetworkReply::readyRead, &loop, [&]()
        {
            body += reply->readAll();
            if (static_cast<std::size_t>(body.size()) > request.maxResponseBytes)
            {
                tooLarge = true;
                reply->abort();
            }
        });
        QElapsedTimer clock;
        clock.start();
        QTimer poll;
        poll.setInterval(25);
        QObject::connect(&poll, &QTimer::timeout, &loop, [&]()
        {
            if (reply->isFinished()) return;
            if (stopToken.stop_requested())
            {
                cancelled = true;
                reply->abort();
            }
            else if (clock.elapsed() > request.timeout.count())
            {
                timedOut = true;
                reply->abort();
            }
        });
        poll.start();
        if (!reply->isFinished()) loop.exec();
        poll.stop();

        if (cancelled) return std::unexpected(HttpError{HttpError::Kind::Cancelled, {}});
        if (timedOut) return std::unexpected(HttpError{HttpError::Kind::Timeout, {}});
        if (tooLarge) return std::unexpected(HttpError{HttpError::Kind::TooLarge, {}});
        if (reply->isOpen()) body += reply->readAll();
        if (static_cast<std::size_t>(body.size()) > request.maxResponseBytes)
        {
            return std::unexpected(HttpError{HttpError::Kind::TooLarge, {}});
        }

        const QVariant statusAttribute = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const int status = statusAttribute.isValid() ? statusAttribute.toInt() : 0;
        if (status >= 300 && status < 400) return std::unexpected(HttpError{HttpError::Kind::Redirect, {}});
        if (status == 0)
        {
            const auto error = reply->error();
            if (error == QNetworkReply::TimeoutError || error == QNetworkReply::OperationCanceledError)
            {
                return std::unexpected(HttpError{HttpError::Kind::Timeout, {}});
            }
            // errorString() may hold the URL: keep only the category
            const bool tls = error == QNetworkReply::SslHandshakeFailedError;
            const bool refused = error == QNetworkReply::ConnectionRefusedError;
            const bool host = error == QNetworkReply::HostNotFoundError;
            return std::unexpected(HttpError{HttpError::Kind::Network,
                                             tls ? "TLS handshake failed" : refused ? "Connection refused"
                                             : host ? "Host not found" : "Network error"});
        }
        return ai::bo::HttpResponse{status, body.toStdString()};
    }
} // namespace gf::desktop
