#pragma once
#include <QByteArray>
#include <QString>
#include <QVector>

struct WifiNetwork {
    QByteArray ssid;
    QString security;
    int signal = 0;
};
struct WifiResult {
    QString message;
    QVector<WifiNetwork> networks;
};
QVector<WifiNetwork> parseWifiScan(const QByteArray &reply);
WifiResult scanWifi(const QString &socketPath);
QString wifiStatus(const QString &socketPath);
QString connectWifi(const QString &socketPath, const WifiNetwork &network, const QString &password);
