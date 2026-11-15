#pragma once

#include "app/compose/ComposePlan.h"

#include <QList>
#include <QString>

#include <memory>
#include <vector>

namespace soundtouch { class SoundTouch; }

/// The soundtrack of a Compose graph, rendered deterministically on demand. The take's stems
/// are decoded once to 44.1 kHz stereo float and placed on the take timeline by their t0; the
/// TimeMap then picks what is heard: cuts drop audio and a speed segment is time-stretched with
/// the pitch kept. Reading is sequential with seeks, so a player can pull small chunks while an
/// export pulls everything.
class AudioMixdown {
public:
    static constexpr int kSampleRate = 44100;

    AudioMixdown();
    ~AudioMixdown();

    AudioMixdown(const AudioMixdown &) = delete;
    AudioMixdown &operator=(const AudioMixdown &) = delete;

    /// Decodes the plan's stems; one that is missing or unreadable is left out.
    bool load(const ComposeTake &take, const AudioMixPlan &plan, const TimeMap &map);
    bool hasAudio() const { return !m_stems.empty(); }

    qint64 totalFrames() const { return m_offsets.isEmpty() ? 0 : m_offsets.last(); }
    qint64 position() const { return m_position; }
    void seekFrame(qint64 outputFrame);
    /// Interleaved stereo float, clipped to [-1, 1]. Fewer frames than asked only at the end.
    qint64 read(float *out, qint64 frames);
    std::vector<float> renderAll();

    static qint64 nsToFrame(qint64 ns) { return ns * kSampleRate / 1'000'000'000LL; }
    static qint64 frameToNs(qint64 frame) { return frame * 1'000'000'000LL / kSampleRate; }

private:
    struct Stem {
        qint64 startFrame = 0;
        std::vector<float> samples;     // interleaved stereo
        float gain = 1.0f;
        bool ducked = false;
        bool trigger = false;

        qint64 endFrame() const { return startFrame + qint64(samples.size() / 2); }
    };

    void buildDuck(const AudioMixPlan &plan);
    void mixBlock(float *dst, qint64 firstFrame, int count) const;
    void beginSegment(int segment, qint64 outputOffset);
    void fillPlain(float *out, int frames);
    void fillStretched(float *out, int frames);

    std::vector<Stem> m_stems;
    std::vector<float> m_duck;
    QList<TimeSegment> m_segments;
    QList<qint64> m_offsets;        // output frame where each segment starts, plus the total

    qint64 m_position = 0;
    int m_segment = 0;
    qint64 m_inSegment = 0;
    qint64 m_sourceCursor = 0;
    bool m_flushed = false;
    std::unique_ptr<soundtouch::SoundTouch> m_stretcher;
};
