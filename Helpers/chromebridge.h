#ifndef CHROMEBRIDGE_H
#define CHROMEBRIDGE_H

#include <QJsonObject>
#include <QObject>
#include <QTcpServer>
#include <functional>

class ChromeBridge : public QObject
{
    Q_OBJECT
public:
    explicit ChromeBridge(QObject *parent = nullptr);
    QString pairingCode() const;
    bool request(const QJsonObject &command, QJsonObject &result, QString &error,
                 const std::function<bool()> &prepare = {});

private:
    void acceptConnection();
    void handleRequest(class QTcpSocket *socket, const QByteArray &request);
    QTcpServer server;
    QString token;
    QJsonObject pending;
    QJsonObject response;
    bool waiting = false;
    bool delivered = false;
    bool readyForDelivery = false;
    QString requestId;

signals:
    void responseReady();
};

#endif
