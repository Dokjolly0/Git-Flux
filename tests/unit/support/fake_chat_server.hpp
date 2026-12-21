#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

// Loopback stand-in for an OpenAI compatible /chat/completions endpoint. Records every complete request (path,
// headers, body) and answers with the configured status, headers and body. Lives on the test's main thread: the
// code under test must call it from a worker while the main thread spins the event loop.
class FakeChatServer final : public QObject
{
public:
    struct Request
    {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };

    int status = 200;
    QByteArray reason = "OK";
    QByteArray body = R"({"choices":[{"message":{"role":"assistant","content":"feat(app): add answer\n\nReturn 42."}}]})";
    QList<QByteArray> extraHeaders;
    /// Never answer (timeouts and cancellation)
    bool silent = false;
    QList<Request> requests;

    FakeChatServer()
    {
        QObject::connect(&m_server, &QTcpServer::newConnection, this, [this]()
        {
            while (auto* socket = m_server.nextPendingConnection())
            {
                QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket]() { onRead(socket); });
                QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
            }
        });
        m_server.listen(QHostAddress::LocalHost, 0);
    }

    [[nodiscard]] QString baseUrl() const { return QStringLiteral("http://127.0.0.1:%1/v1").arg(m_server.serverPort()); }

private:
    void onRead(QTcpSocket* socket)
    {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        const auto headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        Request request;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        request.method = first.value(0);
        request.path = first.value(1);
        qsizetype length = 0;
        for (qsizetype i = 1; i < lines.size(); ++i)
        {
            const auto colon = lines[i].indexOf(':');
            if (colon < 0) continue;
            const QByteArray name = lines[i].left(colon).trimmed().toLower();
            const QByteArray value = lines[i].mid(colon + 1).trimmed();
            request.headers.insert(name, value);
            if (name == "content-length") length = value.toLongLong();
        }
        if (buffer.size() < headerEnd + 4 + length) return;
        request.body = buffer.mid(headerEnd + 4, length);
        m_buffers.remove(socket);
        requests.append(request);
        if (silent) return;

        QByteArray response = "HTTP/1.1 " + QByteArray::number(status) + " " + reason + "\r\n"
            + "Content-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n";
        for (const auto& header : extraHeaders) response += header + "\r\n";
        response += "\r\n" + body;
        socket->write(response);
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};
