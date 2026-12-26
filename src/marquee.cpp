#include "marquee.h"
#include "protocol.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace mk170 {

namespace {

using Glyph3x5 = std::array<uint8_t, 5>;

// Compact 3x5 bitmap font (bit 2 = left, bit 0 = right) for crisp legibility
// on a physical 5-row keyboard matrix (fits 3-4 whole letters at once!).
Glyph3x5 glyphFor(QChar ch) {
    const QChar u = ch.toUpper();
    switch (u.unicode()) {
    case ' ': return {0, 0, 0, 0, 0};
    case '!': return {0x2, 0x2, 0x2, 0x0, 0x2};
    case '?': return {0x7, 0x1, 0x2, 0x0, 0x2};
    case '.': return {0x0, 0x0, 0x0, 0x0, 0x2};
    case ',': return {0x0, 0x0, 0x0, 0x2, 0x4};
    case ':': return {0x0, 0x2, 0x0, 0x2, 0x0};
    case '-': return {0x0, 0x0, 0x7, 0x0, 0x0};
    case '+': return {0x0, 0x2, 0x7, 0x2, 0x0};
    case '/': return {0x1, 0x1, 0x2, 0x4, 0x4};
    case '_': return {0x0, 0x0, 0x0, 0x0, 0x7};
    case '\'': return {0x2, 0x2, 0x0, 0x0, 0x0};

    // Digits 0..9
    case '0': return {0x7, 0x5, 0x5, 0x5, 0x7};
    case '1': return {0x2, 0x6, 0x2, 0x2, 0x7};
    case '2': return {0x7, 0x1, 0x7, 0x4, 0x7};
    case '3': return {0x7, 0x1, 0x7, 0x1, 0x7};
    case '4': return {0x5, 0x5, 0x7, 0x1, 0x1};
    case '5': return {0x7, 0x4, 0x7, 0x1, 0x7};
    case '6': return {0x7, 0x4, 0x7, 0x5, 0x7};
    case '7': return {0x7, 0x1, 0x1, 0x2, 0x2};
    case '8': return {0x7, 0x5, 0x7, 0x5, 0x7};
    case '9': return {0x7, 0x5, 0x7, 0x1, 0x7};

    // Latin A..Z
    case 'A': return {0x2, 0x5, 0x7, 0x5, 0x5};
    case 'B': return {0x6, 0x5, 0x6, 0x5, 0x6};
    case 'C': return {0x7, 0x4, 0x4, 0x4, 0x7};
    case 'D': return {0x6, 0x5, 0x5, 0x5, 0x6};
    case 'E': return {0x7, 0x4, 0x6, 0x4, 0x7};
    case 'F': return {0x7, 0x4, 0x6, 0x4, 0x4};
    case 'G': return {0x7, 0x4, 0x5, 0x5, 0x7};
    case 'H': return {0x5, 0x5, 0x7, 0x5, 0x5};
    case 'I': return {0x7, 0x2, 0x2, 0x2, 0x7};
    case 'J': return {0x1, 0x1, 0x1, 0x5, 0x7};
    case 'K': return {0x5, 0x5, 0x6, 0x5, 0x5};
    case 'L': return {0x4, 0x4, 0x4, 0x4, 0x7};
    case 'M': return {0x5, 0x7, 0x5, 0x5, 0x5};
    case 'N': return {0x7, 0x5, 0x5, 0x5, 0x5};
    case 'O': return {0x7, 0x5, 0x5, 0x5, 0x7};
    case 'P': return {0x7, 0x5, 0x7, 0x4, 0x4};
    case 'Q': return {0x7, 0x5, 0x5, 0x7, 0x1};
    case 'R': return {0x6, 0x5, 0x6, 0x5, 0x5};
    case 'S': return {0x7, 0x4, 0x7, 0x1, 0x7};
    case 'T': return {0x7, 0x2, 0x2, 0x2, 0x2};
    case 'U': return {0x5, 0x5, 0x5, 0x5, 0x7};
    case 'V': return {0x5, 0x5, 0x5, 0x5, 0x2};
    case 'W': return {0x5, 0x5, 0x5, 0x7, 0x5};
    case 'X': return {0x5, 0x5, 0x2, 0x5, 0x5};
    case 'Y': return {0x5, 0x5, 0x2, 0x2, 0x2};
    case 'Z': return {0x7, 0x1, 0x2, 0x4, 0x7};

    // Ukrainian Cyrillic (compact 3x5)
    case u'А': return {0x2, 0x5, 0x7, 0x5, 0x5};
    case u'Б': return {0x7, 0x4, 0x7, 0x5, 0x7};
    case u'В': return {0x6, 0x5, 0x6, 0x5, 0x6};
    case u'Г': return {0x7, 0x4, 0x4, 0x4, 0x4};
    case u'Ґ': return {0x1, 0x7, 0x4, 0x4, 0x4};
    case u'Д': return {0x3, 0x5, 0x5, 0x7, 0x5};
    case u'Е': return {0x7, 0x4, 0x6, 0x4, 0x7};
    case u'Є': return {0x7, 0x4, 0x7, 0x4, 0x7};
    case u'Ж': return {0x5, 0x7, 0x2, 0x7, 0x5};
    case u'З': return {0x7, 0x1, 0x7, 0x1, 0x7};
    case u'И': return {0x5, 0x5, 0x7, 0x5, 0x5};
    case u'І': return {0x2, 0x2, 0x2, 0x2, 0x2};
    case u'Ї': return {0x5, 0x0, 0x2, 0x2, 0x2};
    case u'Й': return {0x7, 0x5, 0x5, 0x7, 0x5};
    case u'К': return {0x5, 0x5, 0x6, 0x5, 0x5};
    case u'Л': return {0x3, 0x5, 0x5, 0x5, 0x5};
    case u'М': return {0x5, 0x7, 0x5, 0x5, 0x5};
    case u'Н': return {0x5, 0x5, 0x7, 0x5, 0x5};
    case u'О': return {0x7, 0x5, 0x5, 0x5, 0x7};
    case u'П': return {0x7, 0x5, 0x5, 0x5, 0x5};
    case u'Р': return {0x7, 0x5, 0x7, 0x4, 0x4};
    case u'С': return {0x7, 0x4, 0x4, 0x4, 0x7};
    case u'Т': return {0x7, 0x2, 0x2, 0x2, 0x2};
    case u'У': return {0x5, 0x5, 0x7, 0x1, 0x7};
    case u'Ф': return {0x7, 0x5, 0x7, 0x2, 0x2};
    case u'Х': return {0x5, 0x5, 0x2, 0x5, 0x5};
    case u'Ц': return {0x5, 0x5, 0x5, 0x7, 0x1};
    case u'Ч': return {0x5, 0x5, 0x7, 0x1, 0x1};
    case u'Ш': return {0x5, 0x5, 0x5, 0x5, 0x7};
    case u'Щ': return {0x5, 0x5, 0x7, 0x7, 0x1};
    case u'Ь': return {0x4, 0x4, 0x7, 0x5, 0x7};
    case u'Ю': return {0x5, 0x7, 0x7, 0x5, 0x7};
    case u'Я': return {0x7, 0x5, 0x7, 0x3, 0x5};

    default: return {0x7, 0x1, 0x2, 0x0, 0x2};
    }
}

int keyRowForY(int y) {
    if (y < 20) return 0;
    if (y < 52) return 1;
    if (y < 80) return 2;
    if (y < 107) return 3;
    if (y < 138) return 4;
    return -1;
}

int keyColForX(int x, int w) {
    // Map each physical key center linearly onto a uniform 19-column grid
    // spanning the entire MK170 width (so staggered rows stay vertically aligned!).
    const int cx = x + w / 2;
    if (cx < 0) return -1;
    return std::clamp(static_cast<int>(std::lround(cx / 28.0)), 0, 19);
}

QColor volumeColorForStep(int step /* 0..9 */) {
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
    // 3px glyph + 2px spacing = 5px per character for crystal-clear separation.
    return text.size() * 5;
}

QVector<QColor> renderMarqueeFrame(const QString &text,
                                   int scrollX,
                                   const QVector<QColor> &,
                                   const QColor &textColor,
                                   bool rainbow,
                                   double phase) {
    // Pure black background maximizes contrast for scrolling bitmap text on physical keycaps.
    QVector<QColor> frame(kKeyMatrixCount, QColor(0, 0, 0));
    if (text.isEmpty())
        return frame;

    const int displayCols = 20;
    const auto &defs = keyDefinitions();
    const QColor crispColor = (textColor.red() + textColor.green() + textColor.blue() < 60)
                                  ? QColor(255, 255, 255)
                                  : textColor;

    for (const auto &k : defs) {
        const int row = keyRowForY(k.y);
        const int col = keyColForX(k.x, k.width);
        if (row < 0 || row >= 5 || col < 0 || col >= displayCols)
            continue;
        // Skip extra-wide modifier/enter keys that blur vertical strokes.
        if (k.width > 42)
            continue;

        const int textCol = scrollX + col;
        if (textCol < 0)
            continue;
        const int charIdx = textCol / 5;
        const int gx = textCol % 5;
        if (charIdx < 0 || charIdx >= text.size() || gx >= 3)
            continue;

        const Glyph3x5 g = glyphFor(text[charIdx]);
        const bool lit = (g[row] & (1 << (2 - gx))) != 0;
        if (lit) {
            if (rainbow) {
                const double hue = std::fmod(col / static_cast<double>(displayCols) + phase * 0.12, 1.0);
                frame[k.index] = QColor::fromHslF(hue, 1.0, 0.52);
            } else {
                frame[k.index] = crispColor;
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
