#pragma once

#include <QColor>
#include <QString>
#include <QVector>

namespace mk170 {

// 5x5 bitmap marquee font (Latin + Digits + Punctuation + Ukrainian Cyrillic).
// Each glyph is 5 rows of 5-bit masks (bit 4 = leftmost pixel).
int marqueeWidth(const QString &text);

// Renders a scrolling pixel-text frame onto the MK170 5-row keyboard body (cmd 0x12).
QVector<QColor> renderMarqueeFrame(const QString &text,
                                   int scrollX,
                                   const QVector<QColor> &baseColors,
                                   const QColor &textColor,
                                   bool rainbow,
                                   double phase);

// Renders a 0..100% volume OSD bar across the number row (keys 1..0).
QVector<QColor> renderVolumeOsdFrame(const QVector<QColor> &baseColors,
                                     int percent,
                                     bool muted,
                                     double phase);

} // namespace mk170
