#pragma once

#include <QByteArray>
#include <QHash>
#include <QHostAddress>
#include <QList>
#include <QObject>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>

// Loopback file server for download tests (task 7.5b): serves byte payloads by path, honours "Range: bytes=N-"
// with 206 and Content-Range, can redirect, ignore Range, cut a response short, or send extra bytes. Lives on the
// test's main thread: the code under test runs on a worker thread while the main thread spins the event loop.
class FakeFileServer final : public QObject
{
public:
    struct Served
    {
        QByteArray path;
        QByteArray range; // the Range header, empty when absent
    };

    QHash<QByteArray, QByteArray> files;
    QHash<QByteArray, QByteArray> redirects; // path -> Location
    bool ignoreRange = false;
    /// Bytes of the body sent before the connection is closed; -1 sends everything.
    qint64 cutAfter = -1;
    /// Appended to every body (a server sending more than declared).
    QByteArray trailing;
    /// Replaces the Content-Range start of 206 answers (a server resuming at the wrong offset); -1 keeps it.
    qint64 wrongRangeStart = -1;
    QList<Served> served;

    FakeFileServer()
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

    [[nodiscard]] QString url(const QString& path) const
    {
        return QStringLiteral("http://127.0.0.1:%1%2").arg(m_server.serverPort()).arg(path);
    }

private:
    void onRead(QTcpSocket* socket)
    {
        QByteArray& buffer = m_buffers[socket];
        buffer += socket->readAll();
        const auto headerEnd = buffer.indexOf("\r\n\r\n");
        if (headerEnd < 0) return;
        const QList<QByteArray> lines = buffer.left(headerEnd).split('\n');
        m_buffers.remove(socket);
        const QByteArray path = lines.value(0).trimmed().split(' ').value(1);
        QByteArray range;
        for (const auto& line : lines)
        {
            if (line.toLower().startsWith("range:")) range = line.mid(6).trimmed();
        }
        served.append({path, range});

        QByteArray head;
        QByteArray body;
        if (redirects.contains(path))
        {
            head = "HTTP/1.1 302 Found\r\nLocation: " + redirects.value(path) + "\r\nContent-Length: 0\r\n";
        }
        else if (!files.contains(path))
        {
            head = "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n";
        }
        else
        {
            const QByteArray& file = files.value(path);
            qint64 start = 0;
            if (!ignoreRange && range.startsWith("bytes=") && range.endsWith('-'))
            {
                start = range.mid(6, range.size() - 7).toLongLong();
            }
            if (start >= file.size() && start > 0)
            {
                head = "HTTP/1.1 416 Range Not Satisfiable\r\nContent-Length: 0\r\n";
            }
            else
            {
                body = file.mid(start) + trailing;
                if (start > 0)
                {
                    const qint64 shown = wrongRangeStart >= 0 ? wrongRangeStart : start;
                    head = "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + QByteArray::number(shown) + "-"
                        + QByteArray::number(file.size() - 1) + "/" + QByteArray::number(file.size()) + "\r\n";
                }
                else
                {
                    head = "HTTP/1.1 200 OK\r\n";
                }
                head += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
                if (cutAfter >= 0) body = body.left(cutAfter);
            }
        }
        socket->write(head + "Connection: close\r\n\r\n" + body);
        socket->flush();
        socket->disconnectFromHost();
    }

    QTcpServer m_server;
    QHash<QTcpSocket*, QByteArray> m_buffers;
};
