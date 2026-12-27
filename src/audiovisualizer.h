#pragma once

#include <QColor>
#include <QObject>
#include <QProcess>
#include <QVector>
#include <cstdint>

// Captures default sink monitor PCM via `parec` (no extra build dependencies),
// computes a 16-band log-spaced FFT spectrum, and renders 7 music-reactive
// keyboard frames for live RAM streaming (cmd 0x12).
class AudioVisualizer : public QObject {
    Q_OBJECT

public:
    enum Mode {
        Equalizer = 0,
        CenterVu = 1,
        HorizontalEq = 2,
        DualHorizontalEq = 3,
        RadialPulse = 4,
        BeatRipples = 5,
        ScrollingWave = 6,
    };

    enum ColorMode {
        ColorDefault = 0,
        ColorRainbow = 1,
        ColorSingle = 2,
    };

    struct Ripple {
        float radius = 0.0f;
        float strength = 0.0f;
        float hue = 0.0f;
    };

    static constexpr int kModeCount = 7;
    static constexpr int kSampleRate = 48000;
    static constexpr int kFftSize = 1024;
    static constexpr int kBandCount = 16;
    static constexpr int kHistoryWidth = 20;

    explicit AudioVisualizer(QObject *parent = nullptr);
    ~AudioVisualizer() override;

    bool available() const { return m_available; }
    bool running() const { return m_running; }
    void setRunning(bool on);
    void setSensitivity(float value);
    float sensitivity() const { return m_sensitivity; }

    const QVector<float> &bands() const { return m_bands; }
    float energy() const { return m_energy; }
    float bass() const { return m_bass; }
    const QVector<Ripple> &ripples() const { return m_ripples; }
    const QVector<float> &waveHistory() const { return m_waveHistory; }
    const QVector<float> &hueHistory() const { return m_hueHistory; }

    // Feeds raw s16le mono PCM samples into the analyzer (exposed for unit tests).
    void processPcmChunk(const QByteArray &pcm, float sensitivity = 1.0f);
    void decayStep();
    void advanceVisuals();
    void resetState();

    // Pure FFT magnitude helper returning kFftSize/2 linear magnitudes.
    static QVector<float> fftMagnitudes(const QVector<float> &samples);

    // Pure renderer turning smoothed bands/energy/ripples/history into a 128-slot RGB frame.
    static QVector<QColor> renderFrame(int mode,
                                       const QVector<float> &bands,
                                       float energy,
                                       float bass,
                                       const QVector<Ripple> &ripples,
                                       const QVector<float> &waveHistory,
                                       const QVector<float> &hueHistory,
                                       int colorMode,
                                       const QColor &customColor,
                                       double phase,
                                       float intensity = 1.0f);

signals:
    void runningChanged();

private:
    void handleProcessOutput();
    void analyzeFrame(float sensitivity);

    bool m_available = false;
    bool m_running = false;
    QProcess *m_process = nullptr;
    QByteArray m_pcmRemainder;
    QVector<float> m_ring;
    int m_ringPos = 0;
    int m_samplesSinceFft = 0;
    float m_agcPeak = 0.04f;
    float m_sensitivity = 1.0f;
    QVector<float> m_bands;
    float m_energy = 0.0f;
    float m_bass = 0.0f;
    float m_prevBass = 0.0f;
    int m_rippleCooldown = 0;
    float m_nextRippleHue = 0.0f;
    QVector<Ripple> m_ripples;
    int m_waveTick = 0;
    QVector<float> m_waveHistory;
    QVector<float> m_hueHistory;
};
