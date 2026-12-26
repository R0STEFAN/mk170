#pragma once

#include "protocol.h"

#include <QByteArray>
#include <QString>
#include <QVector>
#include <array>

struct hid_device_;

namespace mk170 {

enum class DeviceStatus {
    Connected,
    NotFound,
    PermissionDenied,
    IoError,
};

struct DeviceProbeResult {
    DeviceStatus status = DeviceStatus::NotFound;
    QString path;
    QString detail;
};

// Low-level abstraction over the MK170 vendor HID interface (320f:505b, usage 0xff1c:0x92).
class HidTransport {
public:
    virtual ~HidTransport() = default;

    virtual DeviceProbeResult probeAndOpen() = 0;
    virtual void close() = 0;
    virtual bool isOpen() const = 0;
    virtual QString devicePath() const = 0;

    // Raw 64-byte exchange: writes request packet, optionally reads 64-byte response.
    virtual bool exchange(const std::array<uint8_t, kPacketSize> &request,
                          std::array<uint8_t, kPacketSize> *response,
                          int timeoutMs = 1000) = 0;

    QString lastError() const { return m_lastError; }

    // High-level MK170 commands implemented on top of exchange().
    bool beginSession();
    bool endSession();
    bool readActiveProfile(int &profileOut);
    bool readConfig(int profile, KeyboardConfig &out);
    bool writeConfig(const KeyboardConfig &cfg);
    bool readKeymap(QVector<uint32_t> &out);
    bool writeKeymap(const QVector<uint32_t> &assignments);
    bool readCustomRgb(int groupIndex, QVector<QColor> &out);
    bool writeCustomRgb(int groupIndex, const QVector<QColor> &colors);
    bool writeLiveRgb(const QVector<QColor> &colors);
    bool readDeviceInfo(QByteArray &out);

protected:
    void setLastError(const QString &err) { m_lastError = err; }
    bool readBlock(Cmd cmd, uint16_t address, int totalLen, QByteArray &out);
    bool writeBlock(Cmd cmd, uint16_t address, const QByteArray &data);

private:
    QString m_lastError;
};

// Real Linux hidraw transport backed by hidapi-hidraw.
class RealHidTransport final : public HidTransport {
public:
    RealHidTransport();
    ~RealHidTransport() override;

    DeviceProbeResult probeAndOpen() override;
    void close() override;
    bool isOpen() const override;
    QString devicePath() const override { return m_path; }
    bool exchange(const std::array<uint8_t, kPacketSize> &request,
                  std::array<uint8_t, kPacketSize> *response,
                  int timeoutMs = 1000) override;

private:
    struct ::hid_device_ *m_handle = nullptr;
    QString m_path;
};

} // namespace mk170
