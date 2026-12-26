#include "protocol.h"

#include <QJsonArray>
#include <algorithm>
#include <cstring>

namespace mk170 {

namespace {

const KeyDef kRawKeys[] = {
#include "keymap_data.inc"
};

} // namespace

bool KeyboardConfig::operator==(const KeyboardConfig &other) const {
    return profileIndex == other.profileIndex
        && lightMode == other.lightMode
        && brightness == other.brightness
        && speed == other.speed
        && direction == other.direction
        && multicolor == other.multicolor
        && color.rgb() == other.color.rgb()
        && nkro == other.nkro
        && pollingRate == other.pollingRate
        && wasdSwap == other.wasdSwap
        && winLock == other.winLock
        && zzccLedMode == other.zzccLedMode
        && oldLedMode == other.oldLedMode;
}

QJsonObject KeyboardConfig::toJson() const {
    return {
        {"profileIndex", profileIndex},
        {"lightMode", lightMode},
        {"brightness", brightness},
        {"speed", speed},
        {"direction", direction},
        {"multicolor", multicolor},
        {"red", color.red()},
        {"green", color.green()},
        {"blue", color.blue()},
        {"nkro", nkro},
        {"pollingRate", pollingRate},
        {"wasdSwap", wasdSwap},
        {"winLock", winLock},
        {"zzccLedMode", zzccLedMode},
        {"oldLedMode", oldLedMode},
    };
}

KeyboardConfig KeyboardConfig::fromJson(const QJsonObject &obj) {
    KeyboardConfig cfg;
    cfg.profileIndex = std::clamp(obj.value("profileIndex").toInt(0), 0, kProfileCount - 1);
    cfg.lightMode = std::clamp(obj.value("lightMode").toInt(1), 0, 29);
    cfg.brightness = std::clamp(obj.value("brightness").toInt(4), 0, 4);
    cfg.speed = std::clamp(obj.value("speed").toInt(2), 0, 4);
    cfg.direction = std::clamp(obj.value("direction").toInt(0), 0, 3);
    cfg.multicolor = obj.value("multicolor").toBool(true);
    cfg.color = QColor(
        std::clamp(obj.value("red").toInt(0), 0, 255),
        std::clamp(obj.value("green").toInt(180), 0, 255),
        std::clamp(obj.value("blue").toInt(255), 0, 255));
    cfg.nkro = obj.value("nkro").toBool(true);
    cfg.pollingRate = std::clamp(obj.value("pollingRate").toInt(0), 0, 3);
    cfg.wasdSwap = obj.value("wasdSwap").toBool(false);
    cfg.winLock = obj.value("winLock").toBool(false);
    cfg.zzccLedMode = obj.value("zzccLedMode").toInt(0);
    cfg.oldLedMode = obj.value("oldLedMode").toInt(1);
    return cfg;
}

uint16_t packetChecksum(const uint8_t *packet, int size) {
    uint32_t sum = 0;
    for (int i = 3; i < size; ++i)
        sum += packet[i];
    return static_cast<uint16_t>(sum & 0xffffu);
}

bool verifyChecksum(const uint8_t *packet, int size) {
    if (!packet || size < 4)
        return false;
    const uint16_t expected = static_cast<uint16_t>(packet[1] | (packet[2] << 8));
    return packetChecksum(packet, size) == expected;
}

std::array<uint8_t, kPacketSize> buildPacket(Cmd cmd, uint8_t length, uint16_t address,
                                             uint8_t param, const uint8_t *payload) {
    std::array<uint8_t, kPacketSize> buf{};
    buf[0] = kReportId;
    buf[3] = static_cast<uint8_t>(cmd);
    buf[4] = length;
    buf[5] = static_cast<uint8_t>(address & 0xffu);
    buf[6] = static_cast<uint8_t>((address >> 8) & 0xffu);
    buf[7] = param;
    if (payload && length > 0) {
        const int copyLen = std::min<int>(length, kMaxChunkSize);
        std::memcpy(buf.data() + kHeaderSize, payload, static_cast<size_t>(copyLen));
    }
    const uint16_t sum = packetChecksum(buf.data(), kPacketSize);
    buf[1] = static_cast<uint8_t>(sum & 0xffu);
    buf[2] = static_cast<uint8_t>((sum >> 8) & 0xffu);
    return buf;
}

std::array<uint8_t, kProfileBlockSize> encodeProfile(const KeyboardConfig &cfg) {
    std::array<uint8_t, kProfileBlockSize> out{};
    out[0] = static_cast<uint8_t>(std::clamp(cfg.profileIndex, 0, kProfileCount - 1));
    int hwMode = cfg.lightMode;
    // Matches MK170_driver.exe (0x498f12): audio modes 0x1d/0x1e map to 0xfe on wire.
    if (hwMode == 0x1d || hwMode == 0x1e)
        hwMode = 0xfe;
    out[1] = static_cast<uint8_t>(hwMode);
    out[2] = static_cast<uint8_t>(std::clamp(cfg.brightness, 0, 4));
    // Matches MK170_driver.exe (0x498ed0): speed is inverted as (4 - uiSpeed).
    out[3] = static_cast<uint8_t>(4 - std::clamp(cfg.speed, 0, 4));
    out[4] = static_cast<uint8_t>(std::clamp(cfg.direction, 0, 3));
    out[5] = cfg.multicolor ? 1 : 0;
    out[6] = static_cast<uint8_t>(cfg.color.red());
    out[7] = static_cast<uint8_t>(cfg.color.green());
    out[8] = static_cast<uint8_t>(cfg.color.blue());
    out[16] = 0;
    out[18] = static_cast<uint8_t>(cfg.zzccLedMode);
    out[19] = cfg.nkro ? 1 : 0;
    out[20] = static_cast<uint8_t>(std::clamp(cfg.pollingRate, 0, 3));
    out[21] = cfg.wasdSwap ? 1 : 0;
    out[22] = cfg.winLock ? 1 : 0;
    out[25] = static_cast<uint8_t>(cfg.oldLedMode);
    return out;
}

bool decodeProfile(const uint8_t *data, int len, KeyboardConfig &out) {
    if (!data || len < 26)
        return false;
    out.profileIndex = std::clamp<int>(data[0], 0, kProfileCount - 1);
    const int hwMode = data[1];
    out.lightMode = (hwMode == 0xfe) ? 29 : hwMode;
    out.brightness = std::clamp<int>(data[2], 0, 4);
    out.speed = std::clamp<int>(4 - data[3], 0, 4);
    out.direction = std::clamp<int>(data[4], 0, 3);
    // On MK170 hardware, profile byte [5] is 0 for single color, 1 or 0xFF (factory default) for multicolor.
    out.multicolor = (data[5] != 0);
    out.color = QColor(data[6], data[7], data[8]);
    out.zzccLedMode = data[18];
    out.nkro = (data[19] != 0);
    out.pollingRate = std::clamp<int>(data[20], 0, 3);
    out.wasdSwap = (data[21] != 0);
    out.winLock = (data[22] != 0);
    out.oldLedMode = data[25];
    return true;
}

QByteArray encodeKeymap(const QVector<uint32_t> &assignments) {
    // Verified on live MK170: 128 wire slots x 3 bytes big-endian (384 bytes total).
    QByteArray raw(kKeymapByteSize, '\0');
    auto *bytes = reinterpret_cast<uint8_t *>(raw.data());
    const int count = std::min<int>(assignments.size(), kKeyMatrixCount);
    for (int i = 0; i < count; ++i) {
        const uint32_t v = assignments[i];
        bytes[i * 3 + 0] = static_cast<uint8_t>((v >> 16) & 0xffu);
        bytes[i * 3 + 1] = static_cast<uint8_t>((v >> 8) & 0xffu);
        bytes[i * 3 + 2] = static_cast<uint8_t>(v & 0xffu);
    }
    return raw;
}

QVector<uint32_t> decodeKeymap(const QByteArray &raw) {
    QVector<uint32_t> out(kKeyMatrixCount, 0x00200000u);
    const auto *bytes = reinterpret_cast<const uint8_t *>(raw.constData());
    const int count = std::min<int>(kKeyMatrixCount, raw.size() / 3);
    for (int i = 0; i < count; ++i) {
        out[i] = (static_cast<uint32_t>(bytes[i * 3 + 0]) << 16)
               | (static_cast<uint32_t>(bytes[i * 3 + 1]) << 8)
               | static_cast<uint32_t>(bytes[i * 3 + 2]);
    }
    return out;
}

QVector<uint32_t> defaultKeymap() {
    QVector<uint32_t> out(kKeyMatrixCount, 0x00200000u);
    for (const KeyDef &k : keyDefinitions()) {
        if (k.index >= 0 && k.index < kKeyMatrixCount)
            out[k.index] = k.defaultCode;
    }
    return out;
}

QByteArray encodeCustomRgb(const QVector<QColor> &colors) {
    QByteArray raw(kCustomRgbByteSize, '\0');
    auto *bytes = reinterpret_cast<uint8_t *>(raw.data());
    const int count = std::min<int>(colors.size(), kKeyMatrixCount);
    for (int i = 0; i < count; ++i) {
        bytes[i * 3 + 0] = static_cast<uint8_t>(colors[i].red());
        bytes[i * 3 + 1] = static_cast<uint8_t>(colors[i].green());
        bytes[i * 3 + 2] = static_cast<uint8_t>(colors[i].blue());
    }
    return raw;
}

QVector<QColor> decodeCustomRgb(const QByteArray &raw) {
    QVector<QColor> out(kKeyMatrixCount, QColor(0, 0, 0));
    const auto *bytes = reinterpret_cast<const uint8_t *>(raw.constData());
    const int count = std::min<int>(kKeyMatrixCount, raw.size() / 3);
    for (int i = 0; i < count; ++i)
        out[i] = QColor(bytes[i * 3 + 0], bytes[i * 3 + 1], bytes[i * 3 + 2]);
    return out;
}

QVector<QColor> defaultCustomRgb() {
    QVector<QColor> out(kKeyMatrixCount, QColor(0, 180, 255));
    return out;
}

const QVector<KeyDef> &keyDefinitions() {
    static const QVector<KeyDef> defs = [] {
        QVector<KeyDef> list;
        list.reserve(static_cast<int>(std::size(kRawKeys)));
        for (const KeyDef &k : kRawKeys)
            list.push_back(k);
        return list;
    }();
    return defs;
}

const KeyDef *findKeyDef(int hwIndex) {
    for (const KeyDef &k : keyDefinitions()) {
        if (k.index == hwIndex)
            return &k;
    }
    return nullptr;
}

const QVector<LightModeDef> &lightModes() {
    static const QVector<LightModeDef> modes = {
        {0,  "Off",          false, false, false, false},
        {1,  "Wave",         true,  true,  true,  true},
        {2,  "Cloud",        true,  true,  false, true},
        {3,  "Vortex",       true,  true,  false, true},
        {4,  "Spectrum",     false, true,  false, false},
        {5,  "Breathing",    true,  true,  false, true},
        {6,  "Static",       true,  false, false, true},
        {7,  "Trail",        true,  true,  false, true},
        {8,  "Ripple",       true,  true,  false, true},
        {9,  "Laser",        true,  true,  false, true},
        {10, "Stars",        true,  true,  false, true},
        {11, "Fireworks",    true,  true,  false, true},
        {12, "Roll",         true,  true,  true,  true},
        {13, "Wave Bar",     true,  true,  false, true},
        {14, "Supernova",    true,  true,  false, true},
        {15, "Rain",         true,  true,  false, true},
        {16, "Scan",         true,  true,  false, true},
        {17, "Saturation",   true,  true,  false, true},
        {18, "Speed",        true,  true,  false, true},
        {20, "Custom",       false, false, false, false},
    };
    return modes;
}

const QVector<KeyAssignOption> &keyAssignOptions() {
    static const QVector<KeyAssignOption> options = {
        {0x00000000u, "Special",   "Disabled"},
        {0x00200004u, "Letters",   "A"}, {0x00200005u, "Letters", "B"},
        {0x00200006u, "Letters",   "C"}, {0x00200007u, "Letters", "D"},
        {0x00200008u, "Letters",   "E"}, {0x00200009u, "Letters", "F"},
        {0x0020000au, "Letters",   "G"}, {0x0020000bu, "Letters", "H"},
        {0x0020000cu, "Letters",   "I"}, {0x0020000du, "Letters", "J"},
        {0x0020000eu, "Letters",   "K"}, {0x0020000fu, "Letters", "L"},
        {0x00200010u, "Letters",   "M"}, {0x00200011u, "Letters", "N"},
        {0x00200012u, "Letters",   "O"}, {0x00200013u, "Letters", "P"},
        {0x00200014u, "Letters",   "Q"}, {0x00200015u, "Letters", "R"},
        {0x00200016u, "Letters",   "S"}, {0x00200017u, "Letters", "T"},
        {0x00200018u, "Letters",   "U"}, {0x00200019u, "Letters", "V"},
        {0x0020001au, "Letters",   "W"}, {0x0020001bu, "Letters", "X"},
        {0x0020001cu, "Letters",   "Y"}, {0x0020001du, "Letters", "Z"},
        {0x0020001eu, "Digits",    "1"}, {0x0020001fu, "Digits",  "2"},
        {0x00200020u, "Digits",    "3"}, {0x00200021u, "Digits",  "4"},
        {0x00200022u, "Digits",    "5"}, {0x00200023u, "Digits",  "6"},
        {0x00200024u, "Digits",    "7"}, {0x00200025u, "Digits",  "8"},
        {0x00200026u, "Digits",    "9"}, {0x00200027u, "Digits",  "0"},
        {0x00200028u, "Control",   "Enter"},
        {0x00200029u, "Control",   "Esc"},
        {0x0020002au, "Control",   "Backspace"},
        {0x0020002bu, "Control",   "Tab"},
        {0x0020002cu, "Control",   "Space"},
        {0x0020002du, "Symbols",   "-"},
        {0x0020002eu, "Symbols",   "="},
        {0x0020002fu, "Symbols",   "["},
        {0x00200030u, "Symbols",   "]"},
        {0x00200031u, "Symbols",   "\\"},
        {0x00200033u, "Symbols",   ";"},
        {0x00200034u, "Symbols",   "'"},
        {0x00200035u, "Symbols",   "`"},
        {0x00200036u, "Symbols",   ","},
        {0x00200037u, "Symbols",   "."},
        {0x00200038u, "Symbols",   "/"},
        {0x00200039u, "Control",   "CapsLock"},
        {0x0020003au, "Function",  "F1"},  {0x0020003bu, "Function", "F2"},
        {0x0020003cu, "Function",  "F3"},  {0x0020003du, "Function", "F4"},
        {0x0020003eu, "Function",  "F5"},  {0x0020003fu, "Function", "F6"},
        {0x00200040u, "Function",  "F7"},  {0x00200041u, "Function", "F8"},
        {0x00200042u, "Function",  "F9"},  {0x00200043u, "Function", "F10"},
        {0x00200044u, "Function",  "F11"}, {0x00200045u, "Function", "F12"},
        {0x00200046u, "Nav",       "PrintScreen"},
        {0x00200047u, "Nav",       "ScrollLock"},
        {0x00200048u, "Nav",       "Pause"},
        {0x00200049u, "Nav",       "Insert"},
        {0x0020004au, "Nav",       "Home"},
        {0x0020004bu, "Nav",       "PageUp"},
        {0x0020004cu, "Nav",       "Delete"},
        {0x0020004du, "Nav",       "End"},
        {0x0020004eu, "Nav",       "PageDown"},
        {0x0020004fu, "Nav",       "Right"},
        {0x00200050u, "Nav",       "Left"},
        {0x00200051u, "Nav",       "Down"},
        {0x00200052u, "Nav",       "Up"},
        {0x00200053u, "Numpad",    "NumLock"},
        {0x00200054u, "Numpad",    "Num /"},
        {0x00200055u, "Numpad",    "Num *"},
        {0x00200056u, "Numpad",    "Num -"},
        {0x00200057u, "Numpad",    "Num +"},
        {0x00200058u, "Numpad",    "Num Enter"},
        {0x00200059u, "Numpad",    "Num 1"}, {0x0020005au, "Numpad", "Num 2"},
        {0x0020005bu, "Numpad",    "Num 3"}, {0x0020005cu, "Numpad", "Num 4"},
        {0x0020005du, "Numpad",    "Num 5"}, {0x0020005eu, "Numpad", "Num 6"},
        {0x0020005fu, "Numpad",    "Num 7"}, {0x00200060u, "Numpad", "Num 8"},
        {0x00200061u, "Numpad",    "Num 9"}, {0x00200062u, "Numpad", "Num 0"},
        {0x00200063u, "Numpad",    "Num ."},
        {0x00200065u, "Modifiers", "Menu"},
        {0x00200100u, "Modifiers", "Left Ctrl"},
        {0x00200200u, "Modifiers", "Left Shift"},
        {0x00200400u, "Modifiers", "Left Alt"},
        {0x00200800u, "Modifiers", "Left Super"},
        {0x00201000u, "Modifiers", "Right Ctrl"},
        {0x00202000u, "Modifiers", "Right Shift"},
        {0x00204000u, "Modifiers", "Right Alt"},
        {0x00208000u, "Modifiers", "Right Super"},
        {0x00a00100u, "Special",   "Fn"},
        // Consumer / media shortcuts (EVision encoding).
        {0x003000e2u, "Media",     "Mute"},
        {0x003000eau, "Media",     "Volume -"},
        {0x003000e9u, "Media",     "Volume +"},
        {0x003000cdu, "Media",     "Play / Pause"},
        {0x003000b5u, "Media",     "Next Track"},
        {0x003000b6u, "Media",     "Previous Track"},
        {0x003000b7u, "Media",     "Stop"},
        {0x00300192u, "Media",     "Calculator"},
    };
    return options;
}

QString labelForAssignment(uint32_t code) {
    if (code == 0x00200000u || code == 0u)
        return QStringLiteral("Disabled");
    for (const KeyAssignOption &opt : keyAssignOptions()) {
        if (opt.code == code)
            return QString::fromLatin1(opt.label);
    }
    return QStringLiteral("0x%1").arg(code, 8, 16, QLatin1Char('0'));
}

int layoutWidth() {
    int maxX = 0;
    for (const KeyDef &k : keyDefinitions())
        maxX = std::max(maxX, k.x + k.width);
    return maxX;
}

int layoutHeight() {
    int maxY = 0;
    for (const KeyDef &k : keyDefinitions())
        maxY = std::max(maxY, k.y + k.height);
    return maxY;
}

QString udevRuleText() {
    return QStringLiteral(
        "# Evision MK170 RGB Keyboard (320f:505b)\n"
        "KERNEL==\"hidraw*\", ATTRS{idVendor}==\"320f\", ATTRS{idProduct}==\"505b\", MODE=\"0660\", TAG+=\"uaccess\"\n");
}

} // namespace mk170
