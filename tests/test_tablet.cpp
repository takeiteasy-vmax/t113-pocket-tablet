#include "wifi.h"
#include "cedarplayer.h"
#include <QtTest>

class TabletTests : public QObject {
    Q_OBJECT
private slots:
    void scanParsing()
    {
        const auto result = parseWifiScan("bssid / frequency / signal level / flags / ssid\n"
            "aa\t2412\t-70\t[WPA2-PSK-CCMP][ESS]\tHome\\x20WiFi\n"
            "bb\t2412\t-40\t[WPA2-PSK-CCMP][ESS]\tHome WiFi\n"
            "cc\t2437\t-55\t[ESS]\tGuest\n"
            "dd\t2437\t-60\t[WPA2-EAP-CCMP][ESS]\tOffice\n"
            "ee\t2412\t-70\t[ESS]\t\n"
            "malformed\n");
        QCOMPARE(result.size(), 3);
        QCOMPARE(result[0].ssid, QByteArray("Home WiFi"));
        QCOMPARE(result[0].signal, -40);
        QCOMPARE(result[0].security, QString("WPA-Personal"));
        QCOMPARE(result[1].security, QString("Open"));
        QCOMPARE(result[2].security, QString("Unsupported"));
    }
    void unavailableWifi()
    {
        const QString nonexistent = "/nonexistent/wpa-socket";
        QCOMPARE(scanWifi(nonexistent).networks.size(), 0);
        QVERIFY(wifiStatus(nonexistent).contains("unavailable"));
        QVERIFY(connectWifi(nonexistent, {"Home", "WPA-Personal", -40}, "short").contains("8"));
    }
    void socketIntegration()
    {
        const QString socket = qEnvironmentVariable("POCKET_WIFI_TEST_SOCKET");
        if (socket.isEmpty()) QSKIP("Fake wpa_supplicant service unavailable");
        const auto result = scanWifi(socket);
        QCOMPARE(result.networks.size(), 1);
        QCOMPARE(result.networks.first().ssid, QStringLiteral("Pocket 实验室").toUtf8());
        const QString connection = connectWifi(socket, result.networks.first(), "demo-password");
        QVERIFY(connection.startsWith("Connected"));
        QCOMPARE(wifiStatus(socket), QStringLiteral("COMPLETED  Pocket 实验室  192.0.2.10"));
    }
    void missingPlayer()
    {
        if (qEnvironmentVariableIsSet("POCKET_TEST_TPLAYER")) QSKIP("Mock TPlayer is installed for integration test");
        CedarPlayer player;
        QSignalSpy status(&player, &CedarPlayer::status);
        player.open("/nonexistent/video.mp4", QRect(0,0,640,360), 0, 70);
        QVERIFY(!status.isEmpty());
        player.stop();
    }
    void asynchronousPlayer()
    {
        if (!qEnvironmentVariableIsSet("POCKET_TEST_TPLAYER")) QSKIP("Mock ABI library unavailable");
        CedarPlayer player;
        QSignalSpy status(&player, &CedarPlayer::status);
        QSignalSpy progress(&player, &CedarPlayer::progress);
        player.open("mock.mp4", QRect(0,0,640,360), 12000, 70);
        QTRY_VERIFY(status.count() >= 2);
        QCOMPARE(status.last().first().toString(), QString("Playing"));
        QTRY_VERIFY(!progress.isEmpty());
        QCOMPARE(progress.last().at(0).toInt(), 12000);
        QCOMPARE(progress.last().at(1).toInt(), 60000);
        player.pause();
        QCOMPARE(status.last().first().toString(), QString("Paused"));
        player.seek(24000);
        player.resume();
        QTRY_COMPARE(progress.last().at(0).toInt(), 24000);
        player.stop();
        const int samples = progress.count();
        QTest::qWait(600);
        QCOMPARE(progress.count(), samples);
    }
};

QTEST_GUILESS_MAIN(TabletTests)
#include "test_tablet.moc"
