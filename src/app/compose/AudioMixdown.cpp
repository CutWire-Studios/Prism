#include "app/compose/AudioMixdown.h"

#include "core/media/AudioDecoder.h"

#include <soundtouch/SoundTouch.h>

#include <algorithm>
#include <cmath>

namespace {

constexpr int kBlock = 2048;
constexpr float kTriggerThreshold = 0.01f;
constexpr double kEnvelopeReleaseS = 0.02;

bool unity(double speed)
{
    return std::abs(speed - 1.0) < 1e-9;
}

}

AudioMixdown::AudioMixdown() = default;
AudioMixdown::~AudioMixdown() = default;

bool AudioMixdown::load(const ComposeTake &take, const AudioMixPlan &plan, const TimeMap &map)
{
    m_stems.clear();
    m_duck.clear();
    m_segments = map.segments();
    m_offsets.clear();
    for (int i = 0; i < m_segments.size(); ++i)
        m_offsets << nsToFrame(map.outputStartOf(i));
    m_offsets << nsToFrame(map.outputDurationNs());

    for (const AudioMixInput &in : plan.inputs) {
        const TakeStream *stream = take.manifest.stream(in.streamId);
        if (!stream || (stream->role != TakeStream::Mic && stream->role != TakeStream::System))
            continue;
        AudioDecoder decoder;
        if (!decoder.open(take.streamPath(*stream)))
            continue;
        Stem stem;
        stem.startFrame = nsToFrame(stream->t0Ns);
        stem.gain = in.mute ? 0.0f : float(std::pow(10.0, in.gainDb / 20.0));
        stem.trigger = stream->role == TakeStream::Mic && !in.mute;
        stem.ducked = stream->role == TakeStream::System;
        QByteArray chunk;
        while (decoder.decodeNextChunk(chunk)) {
            const auto *samples = reinterpret_cast<const float *>(chunk.constData());
            stem.samples.insert(stem.samples.end(), samples, samples + chunk.size() / sizeof(float));
        }
        if (!stem.samples.empty())
            m_stems.push_back(std::move(stem));
    }
    buildDuck(plan);
    seekFrame(0);
    return true;
}

void AudioMixdown::buildDuck(const AudioMixPlan &plan)
{
    if (!plan.duck || plan.duckAmountDb <= 0)
        return;
    const bool anyTrigger = std::any_of(m_stems.begin(), m_stems.end(), [](const Stem &s) { return s.trigger; });
    const bool anyDucked = std::any_of(m_stems.begin(), m_stems.end(), [](const Stem &s) { return s.ducked; });
    if (!anyTrigger || !anyDucked)
        return;

    qint64 length = 0;
    for (const Stem &s : m_stems)
        length = std::max(length, s.endFrame());
    m_duck.assign(size_t(length), 1.0f);

    const double rate = kSampleRate;
    const float envDecay = float(std::exp(-1.0 / (kEnvelopeReleaseS * rate)));
    const float attack = float(1.0 - std::exp(-1.0 / (std::max(0.1, plan.duckAttackMs) * 1e-3 * rate)));
    const float release = float(1.0 - std::exp(-1.0 / (std::max(0.1, plan.duckReleaseMs) * 1e-3 * rate)));
    const float duckedGain = float(std::pow(10.0, -plan.duckAmountDb / 20.0));

    float env = 0;
    float gain = 1;
    for (qint64 f = 0; f < length; ++f) {
        float level = 0;
        for (const Stem &s : m_stems) {
            const qint64 i = f - s.startFrame;
            if (!s.trigger || i < 0 || f >= s.endFrame())
                continue;
            level = std::max(level, std::max(std::abs(s.samples[size_t(i) * 2]), std::abs(s.samples[size_t(i) * 2 + 1])) * s.gain);
        }
        env = std::max(level, env * envDecay);
        const float target = env > kTriggerThreshold ? duckedGain : 1.0f;
        gain += (target - gain) * (target < gain ? attack : release);
        m_duck[size_t(f)] = gain;
    }
}

void AudioMixdown::mixBlock(float *dst, qint64 firstFrame, int count) const
{
    std::fill(dst, dst + count * 2, 0.0f);
    for (const Stem &s : m_stems) {
        const qint64 from = std::max(firstFrame, s.startFrame);
        const qint64 to = std::min(firstFrame + count, s.endFrame());
        for (qint64 f = from; f < to; ++f) {
            float g = s.gain;
            if (s.ducked && !m_duck.empty() && size_t(f) < m_duck.size())
                g *= m_duck[size_t(f)];
            const size_t i = size_t(f - s.startFrame) * 2;
            const size_t o = size_t(f - firstFrame) * 2;
            dst[o] += s.samples[i] * g;
            dst[o + 1] += s.samples[i + 1] * g;
        }
    }
}

void AudioMixdown::beginSegment(int segment, qint64 outputOffset)
{
    m_segment = segment;
    m_inSegment = outputOffset;
    m_flushed = false;
    if (segment >= m_segments.size())
        return;
    const TimeSegment &seg = m_segments.at(segment);
    m_sourceCursor = nsToFrame(seg.srcStartNs) + qint64(std::llround(double(outputOffset) * seg.speed));
    if (unity(seg.speed))
        return;
    if (!m_stretcher) {
        m_stretcher = std::make_unique<soundtouch::SoundTouch>();
        m_stretcher->setSampleRate(kSampleRate);
        m_stretcher->setChannels(2);
        m_stretcher->setRate(1.0);
        m_stretcher->setPitch(1.0);
        m_stretcher->setSetting(SETTING_USE_QUICKSEEK, 0);
        m_stretcher->setSetting(SETTING_USE_AA_FILTER, 1);
    }
    m_stretcher->clear();
    m_stretcher->setTempo(seg.speed);
}

void AudioMixdown::seekFrame(qint64 outputFrame)
{
    const qint64 total = totalFrames();
    m_position = std::clamp<qint64>(outputFrame, 0, total);
    int seg = 0;
    while (seg < m_segments.size() && m_offsets.at(seg + 1) <= m_position)
        ++seg;
    if (seg < m_segments.size())
        beginSegment(seg, m_position - m_offsets.at(seg));
    else
        m_segment = int(m_segments.size());
}

void AudioMixdown::fillPlain(float *out, int frames)
{
    const qint64 srcEnd = nsToFrame(m_segments.at(m_segment).srcEndNs);
    const int live = int(std::clamp<qint64>(srcEnd - m_sourceCursor, 0, frames));
    if (live > 0)
        mixBlock(out, m_sourceCursor, live);
    std::fill(out + live * 2, out + frames * 2, 0.0f);
    m_sourceCursor += frames;
}

void AudioMixdown::fillStretched(float *out, int frames)
{
    const qint64 srcEnd = nsToFrame(m_segments.at(m_segment).srcEndNs);
    std::vector<float> block(size_t(kBlock) * 2);
    int pulled = 0;
    while (pulled < frames) {
        const unsigned avail = m_stretcher->numSamples();
        if (avail > 0) {
            pulled += int(m_stretcher->receiveSamples(out + pulled * 2, std::min<unsigned>(avail, unsigned(frames - pulled))));
        } else if (!m_flushed) {
            const int count = int(std::clamp<qint64>(srcEnd - m_sourceCursor, 0, kBlock));
            if (count > 0) {
                mixBlock(block.data(), m_sourceCursor, count);
                m_stretcher->putSamples(block.data(), unsigned(count));
                m_sourceCursor += count;
            } else {
                m_stretcher->flush();
                m_flushed = true;
            }
        } else {
            break;
        }
    }
    std::fill(out + pulled * 2, out + frames * 2, 0.0f);
}

qint64 AudioMixdown::read(float *out, qint64 frames)
{
    qint64 written = 0;
    while (written < frames && m_segment < m_segments.size()) {
        const qint64 length = m_offsets.at(m_segment + 1) - m_offsets.at(m_segment);
        const qint64 remaining = length - m_inSegment;
        if (remaining <= 0) {
            beginSegment(m_segment + 1, 0);
            continue;
        }
        const int count = int(std::min<qint64>({frames - written, remaining, 1 << 20}));
        float *dst = out + written * 2;
        if (unity(m_segments.at(m_segment).speed))
            fillPlain(dst, count);
        else
            fillStretched(dst, count);
        for (int i = 0; i < count * 2; ++i)
            dst[i] = std::clamp(dst[i], -1.0f, 1.0f);
        written += count;
        m_inSegment += count;
        m_position += count;
    }
    return written;
}

std::vector<float> AudioMixdown::renderAll()
{
    seekFrame(0);
    std::vector<float> out(size_t(totalFrames()) * 2);
    const qint64 got = read(out.data(), totalFrames());
    out.resize(size_t(got) * 2);
    return out;
}
