#pragma once

#include <QColor>
#include <QObject>
#include <QProcess>
#include <QVector>
#include <cstdint>

// Captures default sink monitor PCM via `parec` (no extra build dependencies),
// computes a 16-band log-spaced FFT spectrum, and renders 4 music-reactive
// keyboard frames for live RAM streaming (cmd 0x12).
class AudioVisualizer : public QObject {
    Q_OBJECT

public:
    enum Mode {
        Equalizer = 0,
        BassPulse = 1,
        CenterVu = 2,
        Spectrum = 3,
    };

    static constexpr int kSampleRate = 48000;
    static constexpr int kFftSize = 1024;
    static constexpr int kBandCount = 16;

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

    // Feeds raw s16le mono PCM samples into the analyzer (exposed for unit tests).
    void processPcmChunk(const QByteArray &pcm, float sensitivity = 1.0f);
    void decayStep();
    void resetState();

    // Pure FFT magnitude helper returning kFftSize/2 linear magnitudes.
    static QVector<float> fftMagnitudes(const QVector<float> &samples);

    // Pure renderer turning smoothed bands/energy into a 128-slot RGB frame.
    static QVector<QColor> renderFrame(int mode,
                                       const QVector<float> &bands,
                                       float energy,
                                       float bass,
                                       const QVector<QColor> &base,
                                       const QColor &accent,
                                       bool rainbow,
                                       double phase);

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
};
