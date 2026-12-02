#pragma once

#include "support/viewmodel_test_prelude.hpp"
#include <QNetworkAccessManager>
#include <QTcpServer>
#include <QTcpSocket>

// Minimal HTTP server standing in for a Gitea API.

// Minimal HTTP server standing in for a Gitea API: records the Authorization header of each
// request and answers with an empty repository list.
class FakeGiteaServer final : public QObject
{
public:
    FakeGiteaServer()
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this]()
        {
            while (auto* socket = m_server.nextPendingConnection())
            {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]()
                {
                    m_buffers[socket] += socket->readAll();
                    const QByteArray& request = m_buffers[socket];
                    if (!request.contains("\r\n\r\n")) return;

                    QString authorization;
                    for (const auto& line : request.split('\n'))
                    {
                        if (line.toLower().startsWith("authorization:"))
                        {
                            authorization = QString::fromUtf8(line.mid(14)).trimmed();
                        }
                    }
                    authorizations.append(authorization);
                    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                                  "Content-Length: 2\r\nConnection: close\r\n\r\n[]");
                    socket->disconnectFromHost();
                    m_buffers.remove(socket);
                });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        m_server.listen(QHostAddress::LocalHost, 0);
    }

    [[nodiscard]] QString url() const
    {
        return QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort());
    }

    QStringList authorizations;

private:
    QTcpServer m_server;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};
