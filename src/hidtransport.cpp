#include "hidtransport.h"

#include <hidapi/hidapi.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <algorithm>
#include <cerrno>
#include <cstring>

namespace mk170 {

namespace {

QString findSysfsHidrawPath() {
    const QDir sysfs("/sys/class/hidraw");
    const QStringList entries = sysfs.entryList(QStringList{"hidraw*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    QString candidate;
    for (const QString &entry : entries) {
        QFile uevent(sysfs.filePath(entry + "/device/uevent"));
        if (!uevent.open(QIODevice::ReadOnly))
            continue;
        const QByteArray text = uevent.readAll().toUpper();
        if (text.contains("0000320F:0000505B")) {
            // hidraw4 on MK170 is the vendor interface (usually highest index).
            const QString devPath = QStringLiteral("/dev/") + entry;
            if (devPath > candidate)
                candidate = devPath;
        }
    }
    return candidate;
}

bool checkDevicePermissionDenied(const QString &devPath) {
    if (devPath.isEmpty())
        return false;
    const QFileInfo info(devPath);
    return info.exists() && (!info.isReadable() || !info.isWritable());
}

} // namespace

bool HidTransport::beginSession() {
    const auto req = buildPacket(Cmd::Begin, 0, 0);
    std::array<uint8_t, kPacketSize> resp{};
    return exchange(req, &resp);
}

bool HidTransport::endSession() {
    const auto req = buildPacket(Cmd::End, 0, 0);
    std::array<uint8_t, kPacketSize> resp{};
    return exchange(req, &resp);
}

bool HidTransport::readBlock(Cmd cmd, uint16_t address, int totalLen, QByteArray &out) {
    out.clear();
    out.reserve(totalLen);
    int offset = 0;
    while (offset < totalLen) {
        const uint8_t chunk = static_cast<uint8_t>(std::min(kMaxChunkSize, totalLen - offset));
        const auto req = buildPacket(cmd, chunk, static_cast<uint16_t>(address + offset));
        std::array<uint8_t, kPacketSize> resp{};
        if (!exchange(req, &resp))
            return false;
        if (resp[7] == 0xff) {
            setLastError(QStringLiteral("Keyboard rejected read command (0xFF)"));
            return false;
        }
        if (resp[7] == 0xfe) {
            setLastError(QStringLiteral("Keyboard busy or unsupported read (0xFE)"));
            return false;
        }
        out.append(reinterpret_cast<const char *>(resp.data() + kHeaderSize), chunk);
        offset += chunk;
    }
    return true;
}

bool HidTransport::writeBlock(Cmd cmd, uint16_t address, const QByteArray &data) {
    int offset = 0;
    const int totalLen = data.size();
    while (offset < totalLen) {
        const uint8_t chunk = static_cast<uint8_t>(std::min(kMaxChunkSize, totalLen - offset));
        const auto *ptr = reinterpret_cast<const uint8_t *>(data.constData()) + offset;
        const auto req = buildPacket(cmd, chunk, static_cast<uint16_t>(address + offset), 0, ptr);
        std::array<uint8_t, kPacketSize> resp{};
        if (!exchange(req, &resp))
            return false;
        if (resp[7] == 0xff) {
            setLastError(QStringLiteral("Keyboard rejected write command (0xFF)"));
            return false;
        }
        if (resp[7] == 0xfe) {
            setLastError(QStringLiteral("Keyboard busy or unsupported write (0xFE)"));
            return false;
        }
        offset += chunk;
    }
    return true;
}

bool HidTransport::readActiveProfile(int &profileOut) {
    QByteArray raw;
    if (!readBlock(Cmd::ReadConfig, 0, 1, raw) || raw.isEmpty())
        return false;
    profileOut = std::clamp<int>(static_cast<uint8_t>(raw[0]), 0, kProfileCount - 1);
    return true;
}

bool HidTransport::readConfig(int profile, KeyboardConfig &out) {
    QByteArray raw;
    const uint16_t addr = static_cast<uint16_t>(std::clamp(profile, 0, kProfileCount - 1) * kProfileStride);
    if (!readBlock(Cmd::ReadConfig, addr, kProfileBlockSize, raw))
        return false;
    return decodeProfile(reinterpret_cast<const uint8_t *>(raw.constData()), raw.size(), out);
}

bool HidTransport::writeConfig(const KeyboardConfig &cfg) {
    // On MK170, the active onboard config always lives at address 0x00 (byte [0] = 0).
    // Profiles 1..3 are stored as separate software presets locally so switching
    // between them never overwrites each other or touches custom per-key RGB memory.
    KeyboardConfig activeCfg = cfg;
    activeCfg.profileIndex = 0;
    const auto encoded = encodeProfile(activeCfg);
    const QByteArray payload(reinterpret_cast<const char *>(encoded.data()),
                             static_cast<int>(encoded.size()));
    if (!beginSession())
        return false;
    const bool ok = writeBlock(Cmd::WriteConfig, 0, payload);
    const bool ended = endSession();
    return ok && ended;
}

bool HidTransport::readKeymap(QVector<uint32_t> &out) {
    QByteArray raw;
    if (!beginSession())
        return false;
    const bool ok = readBlock(Cmd::ReadKeymap, 0, kKeymapByteSize, raw);
    endSession();
    if (!ok)
        return false;
    out = decodeKeymap(raw);
    return true;
}

bool HidTransport::writeKeymap(const QVector<uint32_t> &assignments) {
    const QByteArray raw = encodeKeymap(assignments);
    if (!beginSession())
        return false;
    const bool ok = writeBlock(Cmd::WriteKeymap, 0, raw);
    const bool ended = endSession();
    return ok && ended;
}

bool HidTransport::readCustomRgb(int groupIndex, QVector<QColor> &out) {
    QByteArray raw;
    const uint16_t addr = static_cast<uint16_t>(std::clamp(groupIndex, 0, kCustomGroupCount - 1) << 9);
    if (!beginSession())
        return false;
    const bool ok = readBlock(Cmd::ReadCustomRgb, addr, kCustomRgbByteSize, raw);
    endSession();
    if (!ok)
        return false;
    out = decodeCustomRgb(raw);
    return true;
}

bool HidTransport::writeCustomRgb(int groupIndex, const QVector<QColor> &colors) {
    const QByteArray raw = encodeCustomRgb(colors);
    const uint16_t addr = static_cast<uint16_t>(std::clamp(groupIndex, 0, kCustomGroupCount - 1) << 9);
    if (!beginSession())
        return false;
    const bool ok = writeBlock(Cmd::WriteCustomRgb, addr, raw);
    const bool ended = endSession();
    return ok && ended;
}

bool HidTransport::writeLiveRgb(const QVector<QColor> &colors) {
    // Streams directly to RAM via cmd 0x12 without Begin/End or flash writes.
    const QByteArray raw = encodeCustomRgb(colors);
    return writeBlock(Cmd::WriteLiveRgb, 0, raw);
}

bool HidTransport::readDeviceInfo(QByteArray &out) {
    return readBlock(Cmd::GetInfoBlock, 0, kProfileBlockSize, out);
}

// --- RealHidTransport ---

RealHidTransport::RealHidTransport() {
    hid_init();
}

RealHidTransport::~RealHidTransport() {
    close();
    hid_exit();
}

bool RealHidTransport::isOpen() const {
    return m_handle != nullptr;
}

void RealHidTransport::close() {
    if (m_handle) {
        hid_close(m_handle);
        m_handle = nullptr;
    }
    m_path.clear();
}

DeviceProbeResult RealHidTransport::probeAndOpen() {
    close();
    DeviceProbeResult res;

    hid_device_info *devs = hid_enumerate(kVendorId, kProductId);
    QString preferredPath;
    QString fallbackPath;

    for (hid_device_info *cur = devs; cur; cur = cur->next) {
        const QString p = QString::fromLocal8Bit(cur->path);
        if (cur->usage_page == kVendorUsagePage && cur->usage == kVendorUsage) {
            preferredPath = p;
            break;
        }
        if (cur->interface_number == 1)
            fallbackPath = p;
    }
    hid_free_enumeration(devs);

    const QString target = !preferredPath.isEmpty() ? preferredPath : fallbackPath;
    if (target.isEmpty()) {
        // hid_enumerate skips nodes without read permission on some setups; inspect sysfs too.
        const QString sysfsPath = findSysfsHidrawPath();
        if (!sysfsPath.isEmpty()) {
            if (checkDevicePermissionDenied(sysfsPath)) {
                res.status = DeviceStatus::PermissionDenied;
                res.path = sysfsPath;
                res.detail = QStringLiteral("No read/write permission for %1").arg(sysfsPath);
                return res;
            }
            res.status = DeviceStatus::IoError;
            res.path = sysfsPath;
            res.detail = QStringLiteral("Vendor HID interface (0xFF1C:0x92) not accessible at %1").arg(sysfsPath);
            return res;
        }
        res.status = DeviceStatus::NotFound;
        res.detail = QStringLiteral("Evision MK170 (320f:505b) is not connected");
        return res;
    }

    if (checkDevicePermissionDenied(target)) {
        res.status = DeviceStatus::PermissionDenied;
        res.path = target;
        res.detail = QStringLiteral("No read/write permission for %1").arg(target);
        return res;
    }

    m_handle = hid_open_path(target.toLocal8Bit().constData());
    if (!m_handle) {
        const wchar_t *err = hid_error(nullptr);
        const QString msg = err ? QString::fromWCharArray(err) : QString::fromLocal8Bit(std::strerror(errno));
        res.status = (errno == EACCES || checkDevicePermissionDenied(target))
                         ? DeviceStatus::PermissionDenied
                         : DeviceStatus::IoError;
        res.path = target;
        res.detail = msg;
        return res;
    }

    m_path = target;
    res.status = DeviceStatus::Connected;
    res.path = target;
    return res;
}

bool RealHidTransport::exchange(const std::array<uint8_t, kPacketSize> &request,
                                std::array<uint8_t, kPacketSize> *response,
                                int timeoutMs) {
    if (!m_handle) {
        setLastError(QStringLiteral("Device is not open"));
        return false;
    }
    const int written = hid_write(m_handle, request.data(), request.size());
    if (written < 0) {
        const wchar_t *err = hid_error(m_handle);
        setLastError(err ? QString::fromWCharArray(err) : QStringLiteral("hid_write failed"));
        return false;
    }
    if (!response)
        return true;

    response->fill(0);
    // Discard any unrelated input reports (e.g., keypresses) sharing the interface.
    for (int attempt = 0; attempt < 8; ++attempt) {
        const int read = hid_read_timeout(m_handle, response->data(), response->size(), timeoutMs);
        if (read < 0) {
            const wchar_t *err = hid_error(m_handle);
            setLastError(err ? QString::fromWCharArray(err) : QStringLiteral("hid_read failed"));
            return false;
        }
        if (read == 0) {
            setLastError(QStringLiteral("Timed out waiting for keyboard response"));
            return false;
        }
        if ((*response)[0] == kReportId && (*response)[3] == request[3])
            return true;
    }
    setLastError(QStringLiteral("Did not receive matching response for command 0x%1")
                     .arg(request[3], 2, 16, QLatin1Char('0')));
    return false;
}

} // namespace mk170
