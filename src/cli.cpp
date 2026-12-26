#include "cli.h"

#include "hidtransport.h"
#include "protocol.h"

#include <QColor>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <cstdio>

namespace mk170 {

namespace {

void printJson(const QJsonObject &obj) {
    const QByteArray out = QJsonDocument(obj).toJson(QJsonDocument::Indented);
    std::fwrite(out.constData(), 1, static_cast<size_t>(out.size()), stdout);
    std::fflush(stdout);
}

void printHelp() {
    std::puts(
        "mk170 — Native Linux configurator for Evision MK170 RGB Keyboard (320f:505b)\n\n"
        "Usage:\n"
        "  mk170                 Launch desktop GUI\n"
        "  mk170 status [--json] Show connection status and current config\n"
        "  mk170 light [opts]    Update lighting settings:\n"
        "                          --mode <0..18|20>   (0=off, 1=wave, 4=spectrum, 6=static, 20=custom)\n"
        "                          --brightness <0..4>\n"
        "                          --speed <0..4>\n"
        "                          --color <#RRGGBB>\n"
        "                          --rainbow <0|1>\n"
        "  mk170 polling <Hz>    Set polling rate (1000, 500, 250, 125)\n"
        "  mk170 udev-rule       Print udev rule for non-root hidraw access\n"
        "  mk170 --help          Show this help\n"
        "  mk170 --version       Show version");
}

QString statusString(DeviceStatus st) {
    switch (st) {
    case DeviceStatus::Connected: return QStringLiteral("connected");
    case DeviceStatus::PermissionDenied: return QStringLiteral("permission_denied");
    case DeviceStatus::IoError: return QStringLiteral("io_error");
    case DeviceStatus::NotFound:
    default: return QStringLiteral("not_found");
    }
}

} // namespace

int maybeRunCli(int argc, char *argv[]) {
    if (argc < 2)
        return -1;

    QStringList args;
    for (int i = 1; i < argc; ++i)
        args << QString::fromLocal8Bit(argv[i]);

    const QString cmd = args.first();
    if (cmd == "open" || cmd == "--tray")
        return -1;

    if (cmd == "--help" || cmd == "-h" || cmd == "help") {
        printHelp();
        return 0;
    }
    if (cmd == "--version" || cmd == "-v") {
        std::puts("mk170 0.1.0");
        return 0;
    }
    if (cmd == "udev-rule") {
        const QByteArray rule = udevRuleText().toUtf8();
        std::fwrite(rule.constData(), 1, static_cast<size_t>(rule.size()), stdout);
        return 0;
    }

    const bool wantJson = args.contains("--json");

    if (cmd == "status") {
        RealHidTransport hid;
        const auto probe = hid.probeAndOpen();
        QJsonObject obj{
            {"status", statusString(probe.status)},
            {"path", probe.path},
            {"vid", "320f"},
            {"pid", "505b"},
        };
        if (!probe.detail.isEmpty())
            obj["detail"] = probe.detail;
        if (probe.status == DeviceStatus::Connected) {
            QByteArray info;
            if (hid.readDeviceInfo(info) && info.size() >= 10
                && static_cast<uint8_t>(info[0]) == 0xaa && static_cast<uint8_t>(info[1]) == 0x55) {
                obj["firmware"] = QStringLiteral("%1.%2")
                                      .arg(static_cast<uint8_t>(info[8]))
                                      .arg(static_cast<uint8_t>(info[9]));
            }
            int active = 0;
            if (hid.readActiveProfile(active))
                obj["activeProfile"] = active;
            KeyboardConfig cfg;
            if (hid.readConfig(active, cfg))
                obj["config"] = cfg.toJson();
        }
        if (wantJson) {
            printJson(obj);
        } else {
            std::printf("Device: %s (%s)\n",
                        qPrintable(statusString(probe.status)),
                        qPrintable(probe.path.isEmpty() ? probe.detail : probe.path));
        }
        return probe.status == DeviceStatus::Connected ? 0 : 1;
    }

    if (cmd == "light" || cmd == "polling") {
        RealHidTransport hid;
        const auto probe = hid.probeAndOpen();
        if (probe.status != DeviceStatus::Connected) {
            std::fprintf(stderr, "mk170: %s (%s)\n",
                         qPrintable(statusString(probe.status)),
                         qPrintable(probe.detail));
            return 1;
        }
        int active = 0;
        hid.readActiveProfile(active);
        KeyboardConfig cfg;
        cfg.profileIndex = active;
        hid.readConfig(active, cfg);

        if (cmd == "polling") {
            if (args.size() < 2) {
                std::fprintf(stderr, "mk170: expected polling rate (1000, 500, 250, 125)\n");
                return 1;
            }
            const int hz = args[1].toInt();
            if (hz == 1000) cfg.pollingRate = 0;
            else if (hz == 500) cfg.pollingRate = 1;
            else if (hz == 250) cfg.pollingRate = 2;
            else if (hz == 125) cfg.pollingRate = 3;
            else {
                std::fprintf(stderr, "mk170: invalid polling rate %d\n", hz);
                return 1;
            }
        } else {
            for (int i = 1; i < args.size(); ++i) {
                if (args[i] == "--mode" && i + 1 < args.size())
                    cfg.lightMode = args[++i].toInt();
                else if (args[i] == "--brightness" && i + 1 < args.size())
                    cfg.brightness = args[++i].toInt();
                else if (args[i] == "--speed" && i + 1 < args.size())
                    cfg.speed = args[++i].toInt();
                else if (args[i] == "--rainbow" && i + 1 < args.size())
                    cfg.multicolor = (args[++i].toInt() != 0);
                else if (args[i] == "--color" && i + 1 < args.size()) {
                    const QColor c(args[++i]);
                    if (!c.isValid()) {
                        std::fprintf(stderr, "mk170: invalid color\n");
                        return 1;
                    }
                    cfg.color = c;
                    cfg.multicolor = false;
                }
            }
        }

        if (!hid.writeConfig(cfg)) {
            std::fprintf(stderr, "mk170: failed to write config: %s\n", qPrintable(hid.lastError()));
            return 1;
        }
        if (wantJson)
            printJson(QJsonObject{{"ok", true}, {"config", cfg.toJson()}});
        else
            std::puts("OK");
        return 0;
    }

    std::fprintf(stderr, "mk170: unknown command '%s' (try --help)\n", qPrintable(cmd));
    return 1;
}

} // namespace mk170
