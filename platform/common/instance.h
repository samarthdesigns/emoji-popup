// One running copy per user (Windows, macOS). A second launch tells the first one what to show
// ("settings" or "popup") over a local socket, then exits.
#pragma once
#include <QLocalServer>
#include <QLocalSocket>
#include <QStringList>
#include <functional>

class SingleInstance {
public:
    static QString name() { return QStringLiteral("emoji-popup-") + qEnvironmentVariable("USERNAME", qEnvironmentVariable("USER")); }

    // true: we are the first copy and now listen. false: another copy got the message.
    bool claim(const QStringList &args, std::function<void(const QString &)> onMessage) {
        const QByteArray msg = args.contains("--popup") ? "popup" : "settings";
        {
            QLocalSocket s;
            s.connectToServer(name());
            if (s.waitForConnected(300)) {
                s.write(msg); s.flush(); s.waitForBytesWritten(300); s.disconnectFromServer();
                return false;
            }
        }
        QLocalServer::removeServer(name());   // a stale socket left by a crash
        m_server.setSocketOptions(QLocalServer::UserAccessOption);
        if (!m_server.listen(name())) return true;   // run anyway; only the hand-over is lost
        QObject::connect(&m_server, &QLocalServer::newConnection, &m_server, [this, onMessage] {
            while (QLocalSocket *c = m_server.nextPendingConnection()) {
                QObject::connect(c, &QLocalSocket::readyRead, c, [c, onMessage] { onMessage(QString::fromUtf8(c->readAll()).trimmed()); });
                QObject::connect(c, &QLocalSocket::disconnected, c, &QObject::deleteLater);
            }
        });
        return true;
    }

private:
    QLocalServer m_server;
};
