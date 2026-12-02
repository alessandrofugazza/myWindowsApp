#include "chromebridge.h"

#include <QEventLoop>
#include <QHostAddress>
#include <QJsonDocument>
#include <QProgressDialog>
#include <QSettings>
#include <QTcpSocket>
#include <QTimer>
#include <QUuid>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace {
constexpr quint16 port = 47872;
constexpr qsizetype maxRequestSize = 4 * 1024 * 1024;
}

ChromeBridge::ChromeBridge(QObject *parent) : QObject(parent)
{
    QSettings settings;
    token = settings.value("chromeBridge/token").toString();
    if (token.isEmpty())
    {
        token = QUuid::createUuid().toString(QUuid::Id128)
                + QUuid::createUuid().toString(QUuid::Id128);
        settings.setValue("chromeBridge/token", token);
        settings.sync();
    }
    connect(&server, &QTcpServer::newConnection, this, &ChromeBridge::acceptConnection);
}

QString ChromeBridge::pairingCode() const
{
    return token;
}

bool ChromeBridge::request(const QJsonObject &command, QJsonObject &result, QString &error,
                           const std::function<bool()> &prepare)
{
    if (waiting)
    {
        error = "Another Chrome operation is already in progress.";
        return false;
    }
    if (!server.isListening() && !server.listen(QHostAddress::LocalHost, port))
    {
        error = "Cannot start the Chrome bridge: " + server.errorString();
        return false;
    }
    requestId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    pending = command;
    pending.insert("id", requestId);
    waiting = true;
    delivered = false;
    readyForDelivery = false;
    response = {};
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    connect(this, &ChromeBridge::responseReady, &loop, &QEventLoop::quit);
    QProgressDialog progress("Waiting for the Chrome extension...", QString(), 0, 0,
                             qobject_cast<QWidget *>(parent()));
    progress.setCancelButton(nullptr);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.show();
    bool preparationFailed = false;
    QTimer::singleShot(0, &loop, [&]() {
        if (prepare && !prepare())
        {
            preparationFailed = true;
            loop.quit();
            return;
        }
        readyForDelivery = true;
    });
    timeout.start(40000);
    loop.exec();
    waiting = false;
    pending = {};
    if (preparationFailed)
    {
        error = "Could not focus the selected Chrome window. Nothing was imported.";
        return false;
    }
    if (response.isEmpty())
    {
        error = "Chrome did not respond. Open Chrome and connect the installed extension in Options.";
        return false;
    }
    if (!response.value("ok").toBool())
    {
        error = response.value("error").toString("Chrome operation failed.");
        return false;
    }
    result = response.value("result").toObject();
    return true;
}

void ChromeBridge::acceptConnection()
{
    while (QTcpSocket *socket = server.nextPendingConnection())
    {
        auto *timer = new QTimer(socket);
        timer->setSingleShot(true);
        connect(timer, &QTimer::timeout, socket, &QTcpSocket::disconnectFromHost);
        timer->start(5000);
        connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        connect(socket, &QTcpSocket::readyRead, this, [this, socket]() {
            QByteArray data = socket->property("requestData").toByteArray() + socket->readAll();
            if (data.size() > maxRequestSize)
            {
                socket->disconnectFromHost();
                return;
            }
            socket->setProperty("requestData", data);
            const qsizetype end = data.indexOf("\r\n\r\n");
            if (end < 0)
                return;
            const QList<QByteArray> headers = data.left(end).split('\n');
            qint64 length = -1;
            for (const QByteArray &header : headers)
                if (header.toLower().startsWith("content-length:"))
                    length = header.mid(header.indexOf(':') + 1).trimmed().toLongLong();
            if (length < 0 || length > maxRequestSize)
            {
                socket->disconnectFromHost();
                return;
            }
            if (data.size() >= end + 4 + length)
                handleRequest(socket, data.left(end + 4 + length));
        });
    }
}

void ChromeBridge::handleRequest(QTcpSocket *socket, const QByteArray &data)
{
    const qsizetype end = data.indexOf("\r\n\r\n");
    const QList<QByteArray> headers = data.left(end).split('\n');
    bool authorized = false;
    for (const QByteArray &header : headers)
        if (header.toLower().startsWith("authorization:"))
            authorized = header.mid(header.indexOf(':') + 1).trimmed() == "Bearer " + token.toUtf8();
    QJsonObject reply;
    if (authorized && headers.first().trimmed() == "POST /bridge HTTP/1.1")
    {
        const QJsonObject message = QJsonDocument::fromJson(data.mid(end + 4)).object();
        if (message.value("type") == "poll")
        {
            if (waiting && readyForDelivery && !delivered)
            {
                reply = pending;
                delivered = true;
            }
        }
        else if (message.value("type") == "result"
                 && waiting && message.value("id").toString() == requestId)
        {
            response = message;
            QJsonObject result = response.value("result").toObject();
            result.insert("_foregroundWindow", QString::number(
                              reinterpret_cast<quintptr>(GetForegroundWindow())));
            response.insert("result", result);
            emit responseReady();
        }
    }
    const QByteArray body = QJsonDocument(reply).toJson(QJsonDocument::Compact);
    socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                  + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
}
