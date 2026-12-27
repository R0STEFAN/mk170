#include "audiovisualizer.h"
#include "protocol.h"

#include <QStandardPaths>
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

namespace {

constexpr double kPi = 3.14159265358979323846;

QColor scaleColor(const QColor &c, double k) {
    const double s = std::clamp(k, 0.0, 1.0);
    return QColor(static_cast<int>(c.red() * s),
                  static_cast<int>(c.green() * s),
                  static_cast<int>(c.blue() * s));
}

QColor blendColor(const QColor &a, const QColor &b, double t) {
    const double k = std::clamp(t, 0.0, 1.0);
    return QColor(static_cast<int>(a.red() + (b.red() - a.red()) * k),
                  static_cast<int>(a.green() + (b.green() - a.green()) * k),
                  static_cast<int>(a.blue() + (b.blue() - a.blue()) * k));
}

// Vertical/horizontal VU gradient: emerald green -> amber yellow -> bright red.
QColor meterColor(double level) {
    const double t = std::clamp(level, 0.0, 1.0);
    if (t < 0.55)
        return blendColor(QColor(0, 220, 95), QColor(255, 210, 0), t / 0.55);
    return blendColor(QColor(255, 210, 0), QColor(255, 36, 48), (t - 0.55) / 0.45);
}

// Resolves color according to Default / Rainbow / Single-color modes.
QColor resolveColor(int colorMode,
                    const QColor &defaultCol,
                    double rainbowPos,
                    const QColor &customColor,
                    double phase) {
    if (colorMode == AudioVisualizer::ColorRainbow) {
        const double hue = std::fmod(rainbowPos + phase * 0.08 + 10.0, 1.0);
        return QColor::fromHslF(hue, 0.96, 0.52);
    }
    if (colorMode == AudioVisualizer::ColorSingle) {
        return (customColor.isValid() && customColor.rgb() != qRgb(0, 0, 0))
                   ? customColor
                   : QColor(0, 180, 255);
    }
    return defaultCol;
}

// Standard iterative radix-2 Cooley-Tukey FFT on a Hann-windowed real buffer.
void fftInPlace(QVector<std::complex<double>> &buf) {
    const int n = buf.size();
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1)
            j ^= bit;
        j ^= bit;
        if (i < j)
            std::swap(buf[i], buf[j]);
    }

    for (int len = 2; len <= n; len <<= 1) {
        const double ang = -2.0 * kPi / len;
        const std::complex<double> wlen(std::cos(ang), std::sin(ang));
        for (int i = 0; i < n; i += len) {
            std::complex<double> w(1.0, 0.0);
            for (int j = 0; j < len / 2; ++j) {
                const auto u = buf[i + j];
                const auto v = buf[i + j + len / 2] * w;
                buf[i + j] = u + v;
                buf[i + j + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

} // namespace

AudioVisualizer::AudioVisualizer(QObject *parent)
    : QObject(parent),
      m_ring(kFftSize, 0.0f),
      m_bands(kBandCount, 0.0f),
      m_waveHistory(kHistoryWidth, 0.0f),
      m_hueHistory(kHistoryWidth, 0.0f) {
    m_available = !QStandardPaths::findExecutable(QStringLiteral("parec")).isEmpty();
}

AudioVisualizer::~AudioVisualizer() {
    setRunning(false);
}

void AudioVisualizer::resetState() {
    m_pcmRemainder.clear();
    m_ring.fill(0.0f);
    m_ringPos = 0;
    m_samplesSinceFft = 0;
    m_agcPeak = 0.04f;
    m_bands.fill(0.0f);
    m_energy = 0.0f;
    m_bass = 0.0f;
    m_prevBass = 0.0f;
    m_rippleCooldown = 0;
    m_ripples.clear();
    m_waveTick = 0;
    m_waveHistory.fill(0.0f);
    m_hueHistory.fill(0.0f);
}

void AudioVisualizer::setRunning(bool on) {
    if (m_running == on)
        return;

    if (on) {
        if (!m_available)
            return;
        resetState();
        m_process = new QProcess(this);
        connect(m_process, &QProcess::readyReadStandardOutput,
                this, &AudioVisualizer::handleProcessOutput);
        m_process->start(QStringLiteral("parec"),
                         QStringList{
                             QStringLiteral("--device=@DEFAULT_MONITOR@"),
                             QStringLiteral("--raw"),
                             QStringLiteral("--format=s16le"),
                             QStringLiteral("--channels=1"),
                             QStringLiteral("--rate=48000"),
                             QStringLiteral("--latency-msec=20"),
                         });
        m_running = true;
    } else {
        m_running = false;
        if (m_process) {
            disconnect(m_process, nullptr, this, nullptr);
            m_process->terminate();
            if (!m_process->waitForFinished(300))
                m_process->kill();
            m_process->deleteLater();
            m_process = nullptr;
        }
        resetState();
    }
    emit runningChanged();
}

void AudioVisualizer::setSensitivity(float value) {
    m_sensitivity = std::clamp(value, 0.25f, 4.0f);
}

void AudioVisualizer::handleProcessOutput() {
    if (!m_process)
        return;
    processPcmChunk(m_process->readAllStandardOutput(), m_sensitivity);
}

void AudioVisualizer::processPcmChunk(const QByteArray &pcm, float sensitivity) {
    m_pcmRemainder.append(pcm);
    const int sampleCount = static_cast<int>(m_pcmRemainder.size() / 2);
    if (sampleCount <= 0)
        return;

    const char *raw = m_pcmRemainder.constData();
    for (int i = 0; i < sampleCount; ++i) {
        int16_t s = 0;
        std::memcpy(&s, raw + i * 2, sizeof(s));
        m_ring[m_ringPos] = static_cast<float>(s) / 32768.0f;
        m_ringPos = (m_ringPos + 1) % kFftSize;
        ++m_samplesSinceFft;
        if (m_samplesSinceFft >= kFftSize / 4) {
            m_samplesSinceFft = 0;
            analyzeFrame(sensitivity);
        }
    }
    m_pcmRemainder.remove(0, sampleCount * 2);
}

void AudioVisualizer::decayStep() {
    for (float &b : m_bands)
        b *= 0.88f;
    m_energy *= 0.88f;
    m_bass *= 0.84f;
}

void AudioVisualizer::advanceVisuals() {
    // 1. Beat-triggered expanding ripples (Windows Media Player style).
    if (m_rippleCooldown > 0)
        --m_rippleCooldown;

    const bool beatHit = (m_bass > 0.26f && (m_bass - m_prevBass > 0.06f))
                         || (m_bass > 0.62f && m_rippleCooldown == 0);
    if (beatHit && m_rippleCooldown == 0) {
        Ripple r;
        r.radius = 0.02f;
        r.strength = std::clamp(m_bass * 1.15f, 0.5f, 1.0f);
        r.hue = m_nextRippleHue;
        m_nextRippleHue = std::fmod(m_nextRippleHue + 0.14f, 1.0f);
        m_ripples.append(r);
        if (m_ripples.size() > 6)
            m_ripples.removeFirst();
        m_rippleCooldown = 5; // max ~4 rings/sec so rings stay distinct and clean
    }
    m_prevBass = m_bass;

    for (int i = m_ripples.size() - 1; i >= 0; --i) {
        m_ripples[i].radius += 0.085f;
        m_ripples[i].strength *= 0.955f;
        if (m_ripples[i].radius > 1.45f || m_ripples[i].strength < 0.08f)
            m_ripples.removeAt(i);
    }

    // 2. Scrolling oscilloscope/waterfall history (shifts right->left at ~10 cols/sec).
    if (++m_waveTick >= 2) {
        m_waveTick = 0;
        if (!m_waveHistory.isEmpty()) {
            m_waveHistory.removeFirst();
            m_waveHistory.append(m_energy);
        }
        float wSum = 0.0f;
        float cSum = 0.0f;
        for (int b = 0; b < m_bands.size(); ++b) {
            wSum += m_bands[b];
            cSum += m_bands[b] * static_cast<float>(b);
        }
        const float centroid = (wSum > 0.001f)
                                   ? std::clamp(cSum / (wSum * std::max(1, static_cast<int>(m_bands.size() - 1))), 0.0f, 1.0f)
                                   : 0.0f;
        if (!m_hueHistory.isEmpty()) {
            m_hueHistory.removeFirst();
            m_hueHistory.append(centroid);
        }
    }
}

QVector<float> AudioVisualizer::fftMagnitudes(const QVector<float> &samples) {
    const int n = kFftSize;
    QVector<std::complex<double>> buf(n, {0.0, 0.0});
    const int copyCount = std::min<int>(n, samples.size());
    for (int i = 0; i < copyCount; ++i) {
        const double window = 0.5 * (1.0 - std::cos(2.0 * kPi * i / (n - 1)));
        buf[i] = {static_cast<double>(samples[i]) * window, 0.0};
    }
    fftInPlace(buf);

    QVector<float> mag(n / 2, 0.0f);
    const double norm = 2.0 / n;
    for (int i = 0; i < n / 2; ++i)
        mag[i] = static_cast<float>(std::abs(buf[i]) * norm);
    return mag;
}

void AudioVisualizer::analyzeFrame(float sensitivity) {
    QVector<float> linear(kFftSize);
    for (int i = 0; i < kFftSize; ++i)
        linear[i] = m_ring[(m_ringPos + i) % kFftSize];

    const QVector<float> mag = fftMagnitudes(linear);
    const double binHz = static_cast<double>(kSampleRate) / kFftSize;
    const double minFreq = 50.0;
    const double maxFreq = 14000.0;
    const double logMin = std::log(minFreq);
    const double logMax = std::log(maxFreq);

    QVector<float> rawBands(kBandCount, 0.0f);
    float framePeak = 0.0f;
    float sumAll = 0.0f;
    float sumBass = 0.0f;
    int bassBins = 0;

    for (int b = 0; b < kBandCount; ++b) {
        const double f0 = std::exp(logMin + (logMax - logMin) * b / kBandCount);
        const double f1 = std::exp(logMin + (logMax - logMin) * (b + 1) / kBandCount);
        const int i0 = std::clamp(static_cast<int>(std::floor(f0 / binHz)), 1, kFftSize / 2 - 1);
        const int i1 = std::clamp(static_cast<int>(std::ceil(f1 / binHz)), i0 + 1, kFftSize / 2);
        float peak = 0.0f;
        for (int i = i0; i < i1; ++i)
            peak = std::max(peak, mag[i]);

        // Slight high-frequency tilt compensation so treble bars match perceived loudness.
        const float tilt = 1.0f + 0.08f * b;
        rawBands[b] = peak * tilt;
        framePeak = std::max(framePeak, rawBands[b]);
        sumAll += rawBands[b];
        if (b <= 3) {
            sumBass += rawBands[b];
            ++bassBins;
        }
    }

    // Smooth AGC floor avoids amplifying silence into noise while keeping quiet music alive.
    m_agcPeak = std::max(framePeak, std::max(0.035f, m_agcPeak * 0.992f));
    const float invPeak = std::clamp(sensitivity, 0.25f, 4.0f) / m_agcPeak;

    for (int b = 0; b < kBandCount; ++b) {
        const float norm = std::clamp(std::sqrt(rawBands[b] * invPeak), 0.0f, 1.0f);
        m_bands[b] = (norm > m_bands[b])
                         ? (m_bands[b] + 0.65f * (norm - m_bands[b]))
                         : (m_bands[b] * 0.80f);
    }

    const float rawEnergy = std::clamp(std::sqrt((sumAll / kBandCount) * invPeak * 1.35f), 0.0f, 1.0f);
    const float rawBass = std::clamp(std::sqrt((sumBass / std::max(1, bassBins)) * invPeak * 1.15f), 0.0f, 1.0f);
    m_energy = (rawEnergy > m_energy) ? (m_energy + 0.65f * (rawEnergy - m_energy)) : (m_energy * 0.82f);
    m_bass = (rawBass > m_bass) ? (m_bass + 0.75f * (rawBass - m_bass)) : (m_bass * 0.76f);
}

QVector<QColor> AudioVisualizer::renderFrame(int mode,
                                             const QVector<float> &bands,
                                             float energy,
                                             float bass,
                                             const QVector<Ripple> &ripples,
                                             const QVector<float> &waveHistory,
                                             const QVector<float> &hueHistory,
                                             int colorMode,
                                             const QColor &customColor,
                                             double phase,
                                             float intensity) {
    QVector<QColor> frame(mk170::kKeyMatrixCount, QColor(0, 0, 0));
    const auto &defs = mk170::keyDefinitions();
    const double maxW = std::max(1, mk170::layoutWidth());
    const double maxH = std::max(1, mk170::layoutHeight());
    const int nBands = std::max(1, static_cast<int>(bands.size()));
    const double reach = std::clamp(static_cast<double>(intensity), 0.2, 1.5);

    auto bandAt = [&](double t) -> float {
        if (bands.isEmpty())
            return 0.0f;
        const double pos = std::clamp(t, 0.0, 1.0) * (nBands - 1);
        const int i0 = static_cast<int>(pos);
        const int i1 = std::min(nBands - 1, i0 + 1);
        const double frac = pos - i0;
        return static_cast<float>(bands[i0] * (1.0 - frac) + bands[i1] * frac);
    };

    switch (mode) {
    case Equalizer: {
        // Vertical 16-band spectrum bars rising from bottom row (ny=1) to F-row (ny=0).
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double rowFromBottom = 1.0 - ny;
            const double level = std::clamp(static_cast<double>(bandAt(nx)) * reach, 0.0, 1.0);
            const double cellFill = std::clamp((level - (rowFromBottom - 0.14)) / 0.18, 0.0, 1.0);

            if (cellFill > 0.02) {
                const QColor col = resolveColor(colorMode, meterColor(rowFromBottom), nx * 0.85, customColor, phase);
                frame[k.index] = scaleColor(col, cellFill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case CenterVu: {
        // Symmetric horizontal meter expanding left and right from the center.
        const double amp = std::clamp(static_cast<double>(energy) * 1.1 * reach, 0.0, 1.0);
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double dist = std::abs(nx - 0.5) * 2.0;
            const double threshold = std::clamp(amp + bandAt(dist) * 0.22 * reach, 0.0, 1.0);
            const double fill = std::clamp((threshold - dist + 0.10) / 0.18, 0.0, 1.0);
            if (fill > 0.02) {
                const QColor col = resolveColor(colorMode, meterColor(dist), dist * 0.72, customColor, phase);
                frame[k.index] = scaleColor(col, fill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case HorizontalEq: {
        // Horizontal 6-row equalizer growing left -> right across the full keyboard width.
        // Bottom row shows bass; top F-row shows treble.
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double rowFromBottom = 1.0 - ny;
            const double level = std::clamp(static_cast<double>(bandAt(rowFromBottom)) * 1.05 * reach, 0.0, 1.0);
            const double fill = std::clamp((level - (nx - 0.06)) / 0.12, 0.0, 1.0);
            if (fill > 0.02) {
                const QColor col = resolveColor(colorMode, meterColor(nx), rowFromBottom * 0.8 + nx * 0.2, customColor, phase);
                frame[k.index] = scaleColor(col, fill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case DualHorizontalEq: {
        // Dual horizontal equalizer growing inward from BOTH left & right edges toward center.
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double rowFromBottom = 1.0 - ny;
            const double edgeDist = std::min(nx, 1.0 - nx) * 2.0; // 0 at edges .. 1 at center
            const double level = std::clamp(static_cast<double>(bandAt(rowFromBottom)) * 1.05 * reach, 0.0, 1.0);
            const double fill = std::clamp((level - (edgeDist - 0.08)) / 0.14, 0.0, 1.0);
            if (fill > 0.02) {
                const QColor col = resolveColor(colorMode, meterColor(edgeDist), rowFromBottom * 0.75 + edgeDist * 0.25, customColor, phase);
                frame[k.index] = scaleColor(col, fill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case RadialPulse: {
        // Circular pulsation expanding from the center scaled by bass + overall energy + reach.
        const double pulseRadius = std::clamp((0.18 + bass * 0.72 + energy * 0.35) * reach, 0.08, 1.45);
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double dist = std::hypot((nx - 0.5) * 1.55, (ny - 0.5) * 1.05);
            const double fill = std::clamp((pulseRadius - dist + 0.16) / 0.28, 0.0, 1.0);
            // Highlight the outer rim slightly brighter for a crisp circular ring look.
            const double rim = std::exp(-std::pow((dist - pulseRadius) / 0.14, 2.0)) * (0.45 + 0.55 * bass);
            const double glow = std::clamp(fill * 0.78 + rim * 0.65, 0.0, 1.0);
            if (glow > 0.03) {
                const QColor defCol = blendColor(QColor(0, 195, 255), QColor(255, 65, 160), dist / 1.15);
                const QColor col = resolveColor(colorMode, defCol, dist * 0.65, customColor, phase);
                frame[k.index] = scaleColor(col, glow);
            } else {
                frame[k.index] = QColor(3, 4, 6);
            }
        }
        break;
    }
    case BeatRipples: {
        // Windows Media Player style circular rings expanding outward on beat hits.
        const double maxRadius = 1.45 * reach;
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double dist = std::hypot((nx - 0.5) * 1.55, (ny - 0.5) * 1.05);

            double rAcc = 0.0;
            double gAcc = 0.0;
            double bAcc = 0.0;
            for (const auto &rip : ripples) {
                const double rScaled = rip.radius * reach;
                if (rScaled > maxRadius)
                    continue;
                const double ringWidth = 0.13 * std::clamp(reach, 0.55, 1.35);
                const double band = std::exp(-std::pow((dist - rScaled) / ringWidth, 2.0));
                const double edgeFade = std::clamp(1.0 - rScaled / std::max(0.25, maxRadius), 0.0, 1.0);
                const double intensityVal = band * rip.strength * (0.35 + 0.65 * edgeFade);
                if (intensityVal <= 0.02)
                    continue;
                const QColor defCol = blendColor(QColor(0, 225, 255), QColor(255, 80, 190), std::fmod(rip.hue, 1.0));
                const QColor col = resolveColor(colorMode, defCol, rip.hue + dist * 0.25, customColor, phase);
                rAcc += col.red() * intensityVal;
                gAcc += col.green() * intensityVal;
                bAcc += col.blue() * intensityVal;
            }
            // Subtle core glow at the center reflecting live bass energy.
            const double core = std::exp(-std::pow(dist / (0.22 * std::clamp(reach, 0.5, 1.4)), 2.0)) * bass * 0.35;
            if (core > 0.02) {
                const QColor coreCol = resolveColor(colorMode, QColor(255, 255, 255), dist, customColor, phase);
                rAcc += coreCol.red() * core;
                gAcc += coreCol.green() * core;
                bAcc += coreCol.blue() * core;
            }
            frame[k.index] = QColor(std::clamp(static_cast<int>(rAcc), 0, 255),
                                    std::clamp(static_cast<int>(gAcc), 0, 255),
                                    std::clamp(static_cast<int>(bAcc), 0, 255));
        }
        break;
    }
    case ScrollingWave:
    default: {
        // Live oscilloscope wave scrolling smoothly right -> left across the keyboard.
        const int hSize = std::max(1, static_cast<int>(waveHistory.size()));
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double distFromMid = std::abs(ny - 0.5) * 2.0; // 0 middle row .. 1 top/bottom
            const int colIdx = std::clamp(static_cast<int>(nx * (hSize - 1)), 0, hSize - 1);
            const double amp = waveHistory.isEmpty() ? 0.0 : std::clamp(static_cast<double>(waveHistory[colIdx]) * 1.15 * reach, 0.0, 1.0);
            const double cent = (colIdx < hueHistory.size()) ? hueHistory[colIdx] : 0.0;
            const double fill = std::clamp((amp - (distFromMid - 0.14)) / 0.22, 0.0, 1.0);
            if (fill > 0.02) {
                // Default wave colors shift cyan (bass) -> emerald (mid) -> magenta (treble).
                const QColor defCol = (cent < 0.5)
                                          ? blendColor(QColor(0, 190, 255), QColor(40, 240, 150), cent * 2.0)
                                          : blendColor(QColor(40, 240, 150), QColor(255, 65, 190), (cent - 0.5) * 2.0);
                const QColor col = resolveColor(colorMode, defCol, nx * 0.8 + cent * 0.2, customColor, phase);
                frame[k.index] = scaleColor(col, fill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    }

    return frame;
}
