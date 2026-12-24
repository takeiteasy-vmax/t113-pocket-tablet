#include "wifi.h"
#include <QTemporaryDir>
#include <QThread>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <algorithm>
#ifdef Q_OS_LINUX
#include <sys/socket.h>
#include <sys/un.h>
#include <poll.h>
#include <unistd.h>
#include <cstring>
#endif

static QByteArray unescapeSsid(const QByteArray &input)
{
    QByteArray output;
    for (int i = 0; i < input.size(); ++i) {
        if (input[i] == '\\' && i + 1 < input.size()) {
            if (input[i+1] == 'x' && i + 3 < input.size()) {
                bool good = false;
                int byte = input.mid(i + 2, 2).toInt(&good, 16);
                if (good) { output += char(byte); i += 3; continue; }
            }
            const char next = input[++i];
            switch (next) {
            case 'n': output += '\n'; break;
            case 'r': output += '\r'; break;
            case 't': output += '\t'; break;
            case 'e': output += char(27); break;
            default: output += next; break;
            }
        } else output += input[i];
    }
    return output;
}

QVector<WifiNetwork> parseWifiScan(const QByteArray &reply)
{
    QVector<WifiNetwork> networks;
    QHash<QByteArray, int> indices;
    for (const auto &line : reply.split('\n')) {
        const auto fields = line.split('\t');
        if (fields.size() != 5 || fields[4].isEmpty()) continue;
        bool ok = false;
        const int signal = fields[2].toInt(&ok);
        if (!ok) continue;
        const QByteArray ssid = unescapeSsid(fields[4]);
        if (ssid.isEmpty() || ssid.size() > 32) continue;
        const QByteArray flags = fields[3];
        QString security = flags.contains("PSK") ? QStringLiteral("WPA-Personal") :
            (flags.contains("WPA") || flags.contains("WEP") || flags.contains("OWE") || flags.contains("SAE"))
            ? QStringLiteral("Unsupported") : QStringLiteral("Open");
        const QByteArray key = ssid.toHex() + security.toUtf8();
        if (indices.contains(key)) {
            auto &old = networks[indices[key]];
            old.signal = qMax(old.signal, signal);
        } else {
            indices[key] = networks.size();
            networks.append({ssid, security, signal});
        }
    }
    std::sort(networks.begin(), networks.end(), [](const WifiNetwork &a, const WifiNetwork &b) {
        return a.signal > b.signal;
    });
    return networks;
}

class ControlSocket {
public:
    explicit ControlSocket(const QString &path)
    {
#ifdef Q_OS_LINUX
        if (!directory.isValid()) return;
        sockaddr_un local{}, remote{};
        local.sun_family = remote.sun_family = AF_UNIX;
        const QByteArray localPath = QFile::encodeName(directory.filePath("client"));
        const QByteArray remotePath = QFile::encodeName(path);
        if (localPath.size() >= int(sizeof local.sun_path) || remotePath.size() >= int(sizeof remote.sun_path)) return;
        std::memcpy(local.sun_path, localPath.constData(), size_t(localPath.size()));
        std::memcpy(remote.sun_path, remotePath.constData(), size_t(remotePath.size()));
        fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);
        if (fd >= 0 && (bind(fd, reinterpret_cast<sockaddr *>(&local), sizeof local) ||
                       ::connect(fd, reinterpret_cast<sockaddr *>(&remote), sizeof remote))) {
            ::close(fd); fd = -1;
        }
#else
        Q_UNUSED(path)
#endif
    }
    ~ControlSocket() {
#ifdef Q_OS_LINUX
        if (fd >= 0) ::close(fd);
#endif
    }
    bool valid() const { return fd >= 0; }
    QByteArray request(const QByteArray &command)
    {
#ifdef Q_OS_LINUX
        if (fd < 0 || command.isEmpty() || command.contains('\n') || command.contains('\r')) return {};
        if (send(fd, command.constData(), size_t(command.size()), 0) != command.size()) return {};
        pollfd descriptor{fd, POLLIN, 0};
        if (poll(&descriptor, 1, 2000) != 1 || !(descriptor.revents & POLLIN)) return {};
        QByteArray reply(65536, '\0');
        const auto size = recv(fd, reply.data(), size_t(reply.size()), MSG_TRUNC);
        if (size < 0 || size >= reply.size()) return {};
        reply.resize(int(size));
        return reply;
#else
        Q_UNUSED(command)
        return {};
#endif
    }
private:
    QTemporaryDir directory;
    int fd = -1;
};

static QByteArray field(const QByteArray &status, const QByteArray &key)
{
    for (const auto &line : status.split('\n'))
        if (line.startsWith(key + '=')) return line.mid(key.size() + 1);
    return {};
}

QString wifiStatus(const QString &socketPath)
{
    ControlSocket control(socketPath);
    const auto reply = control.request("STATUS");
    if (reply.isEmpty()) return QStringLiteral("Wi-Fi service unavailable");
    return QStringLiteral("%1  %2  %3").arg(QString::fromUtf8(field(reply, "wpa_state")),
        QString::fromUtf8(unescapeSsid(field(reply, "ssid"))),
        QString::fromUtf8(field(reply, "ip_address"))).trimmed();
}

WifiResult scanWifi(const QString &socketPath)
{
    ControlSocket control(socketPath);
    if (!control.valid()) return {QStringLiteral("Wi-Fi service unavailable"), {}};
    const auto result = control.request("SCAN");
    if (!result.startsWith("OK") && !result.startsWith("FAIL-BUSY"))
        return {QStringLiteral("Wi-Fi scan failed"), {}};
    QThread::msleep(2200);
    const auto reply = control.request("SCAN_RESULTS");
    if (reply.isEmpty() || reply.startsWith("FAIL")) return {QStringLiteral("Scan results unavailable"), {}};
    auto networks = parseWifiScan(reply);
    return {QStringLiteral("%1 networks found").arg(networks.size()), networks};
}

QString connectWifi(const QString &socketPath, const WifiNetwork &network, const QString &password)
{
    if (network.security == "Unsupported") return QStringLiteral("This network security is not supported");
    QByteArray pass = password.toUtf8();
    if (network.security == "WPA-Personal" && (pass.size() < 8 || pass.size() > 63 ||
        std::any_of(pass.begin(), pass.end(), [](char c){ return c < 32 || c > 126; })))
        return QStringLiteral("Use an 8–63 character printable ASCII password");
    ControlSocket control(socketPath);
    bool ok = false;
    const int id = control.request("ADD_NETWORK").trimmed().toInt(&ok);
    if (!ok || id < 0) return QStringLiteral("Cannot create network");
    const auto number = QByteArray::number(id);
    const auto set = [&](const QByteArray &key, const QByteArray &value) {
        return control.request("SET_NETWORK " + number + ' ' + key + ' ' + value).startsWith("OK");
    };
    bool configured = set("ssid", network.ssid.toHex());
    if (network.security == "Open") configured = configured && set("key_mgmt", "NONE");
    else {
        pass.replace("\\", "\\\\"); pass.replace("\"", "\\\"");
        configured = configured && set("key_mgmt", "WPA-PSK") && set("psk", '"' + pass + '"');
    }
    if (configured && control.request("SELECT_NETWORK " + number).startsWith("OK")) {
        QElapsedTimer elapsed; elapsed.start();
        while (elapsed.elapsed() < 18000) {
            const auto status = control.request("STATUS");
            if (field(status, "wpa_state") == "COMPLETED" && field(status, "id") == number) {
                const bool saved = control.request("SAVE_CONFIG").startsWith("OK");
                return saved ? QStringLiteral("Connected; waiting for system DHCP if needed") :
                               QStringLiteral("Connected for this session (save unavailable)");
            }
            QThread::msleep(500);
        }
    }
    control.request("REMOVE_NETWORK " + number);
    control.request("ENABLE_NETWORK all");
    return QStringLiteral("Connection failed; check password and signal");
}
