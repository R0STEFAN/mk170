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

// Vertical VU gradient: emerald green -> amber yellow -> bright red.
QColor meterColor(double level) {
    const double t = std::clamp(level, 0.0, 1.0);
    if (t < 0.55)
        return blendColor(QColor(0, 220, 95), QColor(255, 210, 0), t / 0.55);
    return blendColor(QColor(255, 210, 0), QColor(255, 36, 48), (t - 0.55) / 0.45);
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
      m_bands(kBandCount, 0.0f) {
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
                                             const QVector<QColor> &base,
                                             const QColor &accent,
                                             bool rainbow,
                                             double phase) {
    QVector<QColor> frame(mk170::kKeyMatrixCount, QColor(0, 0, 0));
    const auto &defs = mk170::keyDefinitions();
    const double maxW = std::max(1, mk170::layoutWidth());
    const double maxH = std::max(1, mk170::layoutHeight());
    const int nBands = std::max(1, static_cast<int>(bands.size()));

    auto bandAt = [&](double nx) -> float {
        if (bands.isEmpty())
            return 0.0f;
        const double pos = std::clamp(nx, 0.0, 1.0) * (nBands - 1);
        const int i0 = static_cast<int>(pos);
        const int i1 = std::min(nBands - 1, i0 + 1);
        const double frac = pos - i0;
        return static_cast<float>(bands[i0] * (1.0 - frac) + bands[i1] * frac);
    };

    const QColor fallbackAccent = (accent.isValid() && accent.rgb() != qRgb(0, 0, 0))
                                      ? accent
                                      : QColor(0, 190, 255);

    switch (mode) {
    case Equalizer: {
        // 16 vertical spectrum bars rising from bottom row (ny=1) to F-row (ny=0).
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double rowFromBottom = 1.0 - ny; // ~0.08 bottom .. ~0.92 top
            const double level = std::clamp(static_cast<double>(bandAt(nx)), 0.0, 1.0);
            const double cellStart = rowFromBottom - 0.14;
            const double cellFill = std::clamp((level - cellStart) / 0.18, 0.0, 1.0);

            if (cellFill > 0.02) {
                const QColor col = rainbow
                                       ? QColor::fromHslF(std::fmod(nx * 0.85 + phase * 0.08, 1.0), 0.96, 0.52)
                                       : meterColor(rowFromBottom);
                frame[k.index] = scaleColor(col, cellFill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case BassPulse: {
        // Beat-reactive pulse radiating subtly from the center over dimmed custom layout.
        const double beat = std::clamp(static_cast<double>(bass), 0.0, 1.0);
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double ny = (k.y + k.height * 0.5) / maxH;
            const double dist = std::hypot((nx - 0.5) * 1.6, ny - 0.5);
            const double wave = std::clamp(1.0 - dist * 0.55, 0.25, 1.0);
            const double intensity = std::clamp(0.14 + beat * 0.95 * wave, 0.0, 1.0);

            QColor baseCol = (k.index < base.size()) ? base[k.index] : QColor(0, 0, 0);
            if (rainbow) {
                const double hue = std::fmod(dist * 0.45 - phase * 0.12 + 10.0, 1.0);
                frame[k.index] = scaleColor(QColor::fromHslF(hue, 0.95, 0.52), intensity);
            } else if (baseCol.rgb() != qRgb(0, 0, 0)) {
                const QColor pulsed = blendColor(baseCol, fallbackAccent, beat * 0.65);
                frame[k.index] = scaleColor(pulsed, std::clamp(0.16 + beat * 0.9, 0.0, 1.0));
            } else {
                frame[k.index] = scaleColor(fallbackAccent, beat * wave);
            }
        }
        break;
    }
    case CenterVu: {
        // Symmetric horizontal meter expanding left and right from the center.
        const double amp = std::clamp(static_cast<double>(energy) * 1.1, 0.0, 1.0);
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double dist = std::abs(nx - 0.5) * 2.0; // 0 center .. 1 edges
            const double localBoost = bandAt(dist) * 0.22;
            const double threshold = std::clamp(amp + localBoost, 0.0, 1.0);
            const double fill = std::clamp((threshold - dist + 0.10) / 0.18, 0.0, 1.0);
            if (fill > 0.02) {
                const QColor col = rainbow
                                       ? QColor::fromHslF(std::fmod(dist * 0.72 + phase * 0.12, 1.0), 0.96, 0.52)
                                       : meterColor(dist);
                frame[k.index] = scaleColor(col, fill);
            } else {
                frame[k.index] = QColor(4, 5, 7);
            }
        }
        break;
    }
    case Spectrum:
    default: {
        // Smooth ambient wash: bass (warm), mids (emerald/cyan), highs (blue/violet).
        const double low = bandAt(0.1);
        const double mid = bandAt(0.45);
        const double high = bandAt(0.85);
        for (const auto &k : defs) {
            const double nx = (k.x + k.width * 0.5) / maxW;
            const double local = std::clamp(static_cast<double>(bandAt(nx)), 0.0, 1.0);
            const double glow = std::clamp(0.18 + 0.82 * (0.45 * energy + 0.55 * local), 0.0, 1.0);
            if (rainbow) {
                const double hue = std::fmod(nx * 0.9 - phase * 0.06 + 10.0, 1.0);
                frame[k.index] = QColor::fromHslF(hue, 0.92, 0.10 + 0.44 * glow);
            } else {
                const QColor bassCol = blendColor(QColor(255, 48, 88), QColor(255, 165, 20), low);
                const QColor midCol = blendColor(QColor(0, 215, 150), QColor(0, 185, 255), mid);
                const QColor highCol = blendColor(QColor(70, 120, 255), QColor(185, 80, 255), high);
                const QColor col = (nx < 0.5)
                                       ? blendColor(bassCol, midCol, nx * 2.0)
                                       : blendColor(midCol, highCol, (nx - 0.5) * 2.0);
                frame[k.index] = scaleColor(col, glow);
            }
        }
        break;
    }
    }

    return frame;
}
