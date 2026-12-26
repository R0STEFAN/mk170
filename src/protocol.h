#pragma once

#include <QByteArray>
#include <QColor>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <array>
#include <cstdint>

namespace mk170 {

// Hardware identifiers extracted from MK170_driver.exe (320f:505b) and hidraw descriptor.
constexpr uint16_t kVendorId = 0x320f;
constexpr uint16_t kProductId = 0x505b;
constexpr uint16_t kVendorUsagePage = 0xff1c;
constexpr uint16_t kVendorUsage = 0x0092;

// Packet framing (64-byte vendor HID report, Report ID 0x04).
constexpr uint8_t kReportId = 0x04;
constexpr int kPacketSize = 64;
constexpr int kHeaderSize = 8;
constexpr int kMaxChunkSize = 56; // 0x38 bytes max payload per packet
constexpr int kProfileBlockSize = 34; // 0x22 bytes
constexpr int kProfileStride = 64;    // 0x40 bytes between profiles (verified on hardware)
constexpr int kProfileCount = 3;
constexpr int kCustomGroupCount = 3;
constexpr int kKeyMatrixCount = 128;  // 0x80 hardware wire slots (verified on MK170)
constexpr int kKeymapByteSize = kKeyMatrixCount * 3;    // 384 bytes (128 x 24-bit BE)
constexpr int kCustomRgbByteSize = kKeyMatrixCount * 3; // 384 bytes (128 x [R, G, B])

// Command opcodes from MK170_driver.exe (0x47e540..0x480f34) verified against live MK170.
enum class Cmd : uint8_t {
    Begin = 0x01,
    End = 0x02,
    GetInfoBlock = 0x03,
    ReadConfig = 0x05,
    WriteConfig = 0x06,
    ReadKeymap = 0x07,
    WriteCustomRgb = 0x09,
    ReadCustomRgb = 0x0a,
    WriteLiveRgbAlt = 0x0b,
    WriteLiveRgb = 0x12,
    WriteMacro = 0x15,
    ReadMacro = 0x17,
    ReadDeviceInfo = 0x1a,
    WriteKeymap = 0x1b,
    Reset = 0x1c,
    WriteCustomRgbExt = 0x27,
    Ping = 0xaa,
};

struct KeyDef {
    int index;             // Hardware matrix slot (0..125)
    int x;                 // Normalized X from keyboard origin (0..538)
    int y;                 // Normalized Y from keyboard origin (0..181)
    int width;             // Width in layout units
    int height;            // Height in layout units
    const char *shortName; // Compact keycap label
    const char *fullName;  // Full tooltip/name
    uint32_t defaultCode;  // Default EVision 32-bit assignment
};

struct LightModeDef {
    int id;             // Mode value from default_light.json (1..18, 20)
    const char *nameEn; // Untranslated English label (passed through tr())
    bool supportsColor;
    bool supportsSpeed;
    bool supportsDirection;
    bool supportsRainbow;
};

struct KeyAssignOption {
    uint32_t code;
    const char *group;
    const char *label;
};

struct KeyboardConfig {
    int profileIndex = 0;  // 0..2
    int lightMode = 1;     // 1..18, 20 (custom), 0 (off)
    int brightness = 4;    // 0..4
    int speed = 2;         // UI 0..4 (wire sends 4 - speed)
    int direction = 0;     // 0..1
    bool multicolor = true;
    QColor color = QColor(0, 180, 255);
    bool nkro = true;      // Key6Flag: 1 = NKRO, 0 = 6KRO
    int pollingRate = 0;   // 0=1000Hz, 1=500Hz, 2=250Hz, 3=125Hz
    bool wasdSwap = false; // WFlag
    bool winLock = false;  // WinFlag
    int zzccLedMode = 0;
    int oldLedMode = 1;

    bool operator==(const KeyboardConfig &other) const;
    bool operator!=(const KeyboardConfig &other) const { return !(*this == other); }
    QJsonObject toJson() const;
    static KeyboardConfig fromJson(const QJsonObject &obj);
};

// Packet builders and verification.
std::array<uint8_t, kPacketSize> buildPacket(Cmd cmd, uint8_t length, uint16_t address,
                                             uint8_t param = 0,
                                             const uint8_t *payload = nullptr);
uint16_t packetChecksum(const uint8_t *packet, int size = kPacketSize);
bool verifyChecksum(const uint8_t *packet, int size = kPacketSize);

// Profile encoding/decoding (34-byte block at addr = profile * 0x21).
std::array<uint8_t, kProfileBlockSize> encodeProfile(const KeyboardConfig &cfg);
bool decodeProfile(const uint8_t *data, int len, KeyboardConfig &out);

// Keymap encoding/decoding (512 bytes = 128 x uint32_t LE).
QByteArray encodeKeymap(const QVector<uint32_t> &assignments);
QVector<uint32_t> decodeKeymap(const QByteArray &raw);
QVector<uint32_t> defaultKeymap();

// Custom per-key RGB encoding (378 bytes = 126 x [R, G, B]).
QByteArray encodeCustomRgb(const QVector<QColor> &colors);
QVector<QColor> decodeCustomRgb(const QByteArray &raw);
QVector<QColor> defaultCustomRgb();

// Static tables extracted from MK170_driver assets.
const QVector<KeyDef> &keyDefinitions();
const KeyDef *findKeyDef(int hwIndex);
const QVector<LightModeDef> &lightModes();
const QVector<KeyAssignOption> &keyAssignOptions();
QString labelForAssignment(uint32_t code);
int layoutWidth();
int layoutHeight();

// Convenience udev rule text matching this exact keyboard.
QString udevRuleText();

} // namespace mk170
