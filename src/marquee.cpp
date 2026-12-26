#include "marquee.h"
#include "protocol.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace mk170 {

namespace {

using Glyph = std::array<uint8_t, 5>;

// Crisp 5x5 bitmap glyphs (bit 4 = left, bit 0 = right).
Glyph glyphFor(QChar ch) {
    const QChar u = ch.toUpper();
    switch (u.unicode()) {
    case ' ': return {0, 0, 0, 0, 0};
    case '!': return {0x04, 0x04, 0x04, 0x00, 0x04};
    case '?': return {0x0e, 0x11, 0x02, 0x00, 0x04};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x04};
    case ',': return {0x00, 0x00, 0x00, 0x04, 0x08};
    case ':': return {0x00, 0x04, 0x00, 0x04, 0x00};
    case '-': return {0x00, 0x00, 0x1f, 0x00, 0x00};
    case '+': return {0x00, 0x04, 0x1f, 0x04, 0x00};
    case '/': return {0x01, 0x02, 0x04, 0x08, 0x10};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x1f};
    case '\'': return {0x04, 0x04, 0x00, 0x00, 0x00};

    // Digits 0..9
    case '0': return {0x0e, 0x13, 0x15, 0x19, 0x0e};
    case '1': return {0x04, 0x0c, 0x04, 0x04, 0x0e};
    case '2': return {0x0e, 0x11, 0x06, 0x08, 0x1f};
    case '3': return {0x1e, 0x01, 0x0e, 0x01, 0x1e};
    case '4': return {0x12, 0x12, 0x1f, 0x02, 0x02};
    case '5': return {0x1f, 0x10, 0x1e, 0x01, 0x1e};
    case '6': return {0x0e, 0x10, 0x1e, 0x11, 0x0e};
    case '7': return {0x1f, 0x01, 0x02, 0x04, 0x04};
    case '8': return {0x0e, 0x11, 0x0e, 0x11, 0x0e};
    case '9': return {0x0e, 0x11, 0x0f, 0x01, 0x0e};

    // Latin A..Z
    case 'A': return {0x0e, 0x11, 0x1f, 0x11, 0x11};
    case 'B': return {0x1e, 0x11, 0x1e, 0x11, 0x1e};
    case 'C': return {0x0f, 0x10, 0x10, 0x10, 0x0f};
    case 'D': return {0x1c, 0x12, 0x11, 0x12, 0x1c};
    case 'E': return {0x1f, 0x10, 0x1e, 0x10, 0x1f};
    case 'F': return {0x1f, 0x10, 0x1e, 0x10, 0x10};
    case 'G': return {0x0f, 0x10, 0x13, 0x11, 0x0f};
    case 'H': return {0x11, 0x11, 0x1f, 0x11, 0x11};
    case 'I': return {0x0e, 0x04, 0x04, 0x04, 0x0e};
    case 'J': return {0x07, 0x02, 0x02, 0x12, 0x0c};
    case 'K': return {0x11, 0x12, 0x1c, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x1f};
    case 'M': return {0x11, 0x1b, 0x15, 0x11, 0x11};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11};
    case 'O': return {0x0e, 0x11, 0x11, 0x11, 0x0e};
    case 'P': return {0x1e, 0x11, 0x1e, 0x10, 0x10};
    case 'Q': return {0x0e, 0x11, 0x15, 0x12, 0x0d};
    case 'R': return {0x1e, 0x11, 0x1e, 0x12, 0x11};
    case 'S': return {0x0f, 0x10, 0x0e, 0x01, 0x1e};
    case 'T': return {0x1f, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x0e};
    case 'V': return {0x11, 0x11, 0x11, 0x0a, 0x04};
    case 'W': return {0x11, 0x11, 0x15, 0x1b, 0x11};
    case 'X': return {0x11, 0x0a, 0x04, 0x0a, 0x11};
    case 'Y': return {0x11, 0x0a, 0x04, 0x04, 0x04};
    case 'Z': return {0x1f, 0x02, 0x04, 0x08, 0x1f};

    // Ukrainian Cyrillic
    case u'А': return {0x0e, 0x11, 0x1f, 0x11, 0x11};
    case u'Б': return {0x1f, 0x10, 0x1e, 0x11, 0x1e};
    case u'В': return {0x1e, 0x11, 0x1e, 0x11, 0x1e};
    case u'Г': return {0x1f, 0x10, 0x10, 0x10, 0x10};
    case u'Ґ': return {0x03, 0x1f, 0x10, 0x10, 0x10};
    case u'Д': return {0x0e, 0x0a, 0x0a, 0x1f, 0x11};
    case u'Е': return {0x1f, 0x10, 0x1e, 0x10, 0x1f};
    case u'Є': return {0x0f, 0x10, 0x1e, 0x10, 0x0f};
    case u'Ж': return {0x15, 0x0e, 0x04, 0x0e, 0x15};
    case u'З': return {0x1e, 0x01, 0x0e, 0x01, 0x1e};
    case u'И': return {0x11, 0x13, 0x15, 0x19, 0x11};
    case u'І': return {0x0e, 0x04, 0x04, 0x04, 0x0e};
    case u'Ї': return {0x0a, 0x00, 0x04, 0x04, 0x04};
    case u'Й': return {0x0e, 0x11, 0x13, 0x15, 0x19};
    case u'К': return {0x11, 0x12, 0x1c, 0x12, 0x11};
    case u'Л': return {0x07, 0x09, 0x09, 0x09, 0x11};
    case u'М': return {0x11, 0x1b, 0x15, 0x11, 0x11};
    case u'Н': return {0x11, 0x11, 0x1f, 0x11, 0x11};
    case u'О': return {0x0e, 0x11, 0x11, 0x11, 0x0e};
    case u'П': return {0x1f, 0x11, 0x11, 0x11, 0x11};
    case u'Р': return {0x1e, 0x11, 0x1e, 0x10, 0x10};
    case u'С': return {0x0f, 0x10, 0x10, 0x10, 0x0f};
    case u'Т': return {0x1f, 0x04, 0x04, 0x04, 0x04};
    case u'У': return {0x11, 0x11, 0x0f, 0x01, 0x0e};
    case u'Ф': return {0x0e, 0x15, 0x1f, 0x04, 0x04};
    case u'Х': return {0x11, 0x0a, 0x04, 0x0a, 0x11};
    case u'Ц': return {0x12, 0x12, 0x12, 0x1f, 0x01};
    case u'Ч': return {0x11, 0x11, 0x0f, 0x01, 0x01};
    case u'Ш': return {0x15, 0x15, 0x15, 0x15, 0x1f};
    case u'Щ': return {0x15, 0x15, 0x15, 0x1f, 0x01};
    case u'Ь': return {0x10, 0x10, 0x1e, 0x11, 0x1e};
    case u'Ю': return {0x16, 0x19, 0x1d, 0x19, 0x16};
    case u'Я': return {0x0f, 0x11, 0x0f, 0x09, 0x11};

    default: return {0x0e, 0x11, 0x04, 0x00, 0x04};
    }
}

int keyRowForY(int y) {
    // Physical normalized Y values from MK170 keymap_data.inc:
    // Row 0 (F-row):   y = 0
    // Row 1 (Num-row): y = 38
    // Row 2 (Q-row):   y = 66
    // Row 3 (A-row):   y = 93
    // Row 4 (Z-row):   y = 121
    // Row 5 (Space):   y = 149 (kept dim/background for crisp 5-row contrast)
    if (y < 20) return 0;
    if (y < 52) return 1;
    if (y < 80) return 2;
    if (y < 107) return 3;
    if (y < 138) return 4;
    return -1;
}

int keyColForX(int x, int w) {
    // Main keyboard block spans roughly x = 0..412 (~15 cols across),
    // numpad starts at x = 429 (~cols 16..18).
    const int cx = x + w / 2;
    if (cx < 0) return -1;
    if (cx >= 425)
        return 15 + std::clamp((cx - 425) / 28, 0, 3);
    return std::clamp(cx / 28, 0, 14);
}

QColor volumeColorForStep(int step /* 0..9 */) {
    // Smooth green -> yellow -> orange -> red gradient.
    const double t = step / 9.0;
    if (t < 0.5) {
        const double k = t * 2.0;
        return QColor(static_cast<int>(255 * k), 220, 40);
    }
    const double k = (t - 0.5) * 2.0;
    return QColor(255, static_cast<int>(220 * (1.0 - k)), 20);
}

} // namespace

int marqueeWidth(const QString &text) {
    if (text.isEmpty())
        return 0;
    return text.size() * 6; // 5px glyph + 1px gap
}

QVector<QColor> renderMarqueeFrame(const QString &text,
                                   int scrollX,
                                   const QVector<QColor> &baseColors,
                                   const QColor &textColor,
                                   bool rainbow,
                                   double phase) {
    QVector<QColor> frame(kKeyMatrixCount, QColor(0, 0, 0));
    // Very dim background tint so scrolling letters stay crisp and readable.
    for (int i = 0; i < std::min<int>(baseColors.size(), frame.size()); ++i) {
        const QColor &b = baseColors[i];
        frame[i] = QColor(b.red() / 12, b.green() / 12, b.blue() / 12);
    }

    if (text.isEmpty())
        return frame;

    const int displayCols = 19; // spans Esc..Del/PgUp/PgDn + numpad nicely
    const auto &defs = keyDefinitions();

    for (const auto &k : defs) {
        const int row = keyRowForY(k.y);
        const int col = keyColForX(k.x, k.width);
        if (row < 0 || row >= 5 || col < 0 || col >= displayCols)
            continue;

        const int textCol = scrollX + col;
        if (textCol < 0)
            continue;
        const int charIdx = textCol / 6;
        const int gx = textCol % 6;
        if (charIdx < 0 || charIdx >= text.size() || gx >= 5)
            continue;

        const Glyph g = glyphFor(text[charIdx]);
        const bool lit = (g[row] & (1 << (4 - gx))) != 0;
        if (lit) {
            if (rainbow) {
                const double hue = std::fmod(col / static_cast<double>(displayCols) + phase * 0.15, 1.0);
                frame[k.index] = QColor::fromHslF(hue, 1.0, 0.52);
            } else {
                frame[k.index] = textColor;
            }
        }
    }
    return frame;
}

QVector<QColor> renderVolumeOsdFrame(const QVector<QColor> &baseColors,
                                     int percent,
                                     bool muted,
                                     double phase) {
    QVector<QColor> frame(kKeyMatrixCount, QColor(0, 0, 0));
    // Dim the rest of the keyboard gently so the 1..0 volume meter pops like an OSD.
    for (int i = 0; i < std::min<int>(baseColors.size(), frame.size()); ++i) {
        const QColor &b = baseColors[i];
        frame[i] = QColor(b.red() / 4, b.green() / 4, b.blue() / 4);
    }

    const int clamped = std::clamp(percent, 0, 100);
    const char *stepLabels[10] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
    const double mutePulse = 0.25 + 0.75 * (0.5 + 0.5 * std::sin(phase * 4.5));

    for (const auto &k : keyDefinitions()) {
        int step = -1;
        for (int s = 0; s < 10; ++s) {
            if (std::strcmp(k.fullName, stepLabels[s]) == 0) {
                step = s;
                break;
            }
        }
        if (step < 0)
            continue;

        if (muted) {
            frame[k.index] = QColor(static_cast<int>(255 * mutePulse), 0, 0);
            continue;
        }

        const int lo = step * 10;
        const int hi = lo + 10;
        if (clamped >= hi) {
            frame[k.index] = volumeColorForStep(step);
        } else if (clamped > lo) {
            const double frac = (clamped - lo) / 10.0;
            const QColor c = volumeColorForStep(step);
            frame[k.index] = QColor(static_cast<int>(c.red() * frac),
                                    static_cast<int>(c.green() * frac),
                                    static_cast<int>(c.blue() * frac));
        } else {
            frame[k.index] = QColor(12, 12, 16);
        }
    }
    return frame;
}

} // namespace mk170
