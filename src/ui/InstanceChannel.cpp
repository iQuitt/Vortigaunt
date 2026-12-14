// Copyright (C) 2026 iQuit (https://github.com/iQuitt)
// Additional terms under GPL section 7: see ADDITIONAL-TERMS.md

#include "InstanceChannel.h"

#include <QByteArray>
#include <QCryptographicHash>
#include <QDir>
#include <QLocalServer>
#include <QLocalSocket>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace InstanceChannel
{
QString name(const QString& purpose)
{
    // pipe names are machine wide: another user's window must not get the files
    const QByteArray user = QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha1).toHex().left(12);
    return QStringLiteral("VortigauntTool-%1-%2").arg(purpose, QString::fromLatin1(user));
}

bool send(const QString& purpose, const QStringList& files)
{
    QLocalSocket socket;
    socket.connectToServer(name(purpose));
    if (!socket.waitForConnected(300)) return false;
#ifdef Q_OS_WIN
    // Explorer gave this launch the foreground; the open window may take it
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    socket.write(files.join(QLatin1Char('\n')).toUtf8());
    socket.flush();
    const bool written = socket.waitForBytesWritten(2000) || socket.bytesToWrite() == 0;
    socket.disconnectFromServer();
    if (socket.state() != QLocalSocket::UnconnectedState) socket.waitForDisconnected(2000);
    return written;
}

QLocalServer* listen(const QString& purpose, QObject* parent, const std::function<void(const QStringList&)>& received)
{
    auto* server = new QLocalServer(parent);
    server->setSocketOptions(QLocalServer::UserAccessOption);
    if (!server->listen(name(purpose)))
    {
        delete server;
        return nullptr;
    }
    QObject::connect(server, &QLocalServer::newConnection, server, [server, received]() {
        while (QLocalSocket* socket = server->nextPendingConnection())
        {
            auto* data = new QByteArray();
            QObject::connect(socket, &QLocalSocket::readyRead, socket, [socket, data]() { *data += socket->readAll(); });
            QObject::connect(socket, &QLocalSocket::disconnected, server, [socket, data, received]() {
                *data += socket->readAll();
                const QStringList files = QString::fromUtf8(*data).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                delete data;
                socket->deleteLater();
                if (!files.isEmpty()) received(files);
            });
        }
    });
    return server;
}
}
