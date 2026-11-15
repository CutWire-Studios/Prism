#include "ComposeTakeFixture.h"

#include "app/compose/AudioMixdown.h"

#include <QCoreApplication>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <vector>

namespace {

using Samples = std::vector<float>;

constexpr int kRate = AudioMixdown::kSampleRate;
constexpr qint64 kSec = 1'000'000'000;

double rms(const Samples &s, double fromS, double toS)
{
    const qint64 a = qint64(fromS * kRate) * 2;
    const qint64 b = std::min<qint64>(qint64(toS * kRate) * 2, qint64(s.size()));
    double sum = 0;
    for (qint64 i = a; i < b; i += 2)
        sum += double(s[size_t(i)]) * s[size_t(i)];
    return std::sqrt(sum / std::max<qint64>(1, (b - a) / 2));
}

double peak(const Samples &s, double fromS, double toS)
{
    double p = 0;
    const qint64 b = std::min<qint64>(qint64(toS * kRate) * 2, qint64(s.size()));
    for (qint64 i = qint64(fromS * kRate) * 2; i < b; i += 2)
        p = std::max(p, double(std::abs(s[size_t(i)])));
    return p;
}

double tone(const Samples &s, double hz, double fromS, double toS)
{
    const qint64 a = qint64(fromS * kRate);
    const qint64 b = std::min<qint64>(qint64(toS * kRate), qint64(s.size() / 2));
    double re = 0, im = 0;
    for (qint64 i = a; i < b; ++i) {
        const double ph = 2.0 * M_PI * hz * double(i) / kRate;
        re += s[size_t(i) * 2] * std::cos(ph);
        im += s[size_t(i) * 2] * std::sin(ph);
    }
    return 2.0 * std::hypot(re, im) / double(b - a);
}

int zeroCrossings(const Samples &s)
{
    int n = 0;
    for (size_t i = 2; i < s.size(); i += 2) {
        if ((s[i - 2] < 0) != (s[i] < 0))
            ++n;
    }
    return n;
}

}

class TestAudioMixdown : public QObject {
    Q_OBJECT

private:
    ComposeTake open(const QList<ComposeFixture::StemSpec> &stems)
    {
        m_dir = std::make_unique<QTemporaryDir>();
        [&] { QVERIFY(m_dir->isValid()); QVERIFY(ComposeFixture::writeFullTake(m_dir->path(), stems)); }();
        auto take = ComposeTake::load(m_dir->path());
        return take.value_or(ComposeTake());
    }

    static AudioMixPlan plan(std::initializer_list<AudioMixInput> inputs)
    {
        AudioMixPlan p;
        p.inputs = inputs;
        return p;
    }

    static TimeMap whole() { return TimeMap::wholeTake(0, 3 * kSec); }

    std::unique_ptr<QTemporaryDir> m_dir;

private slots:
    void honoursStemOffset()
    {
        const ComposeTake take = open({{QStringLiteral("mic"), TakeStream::Mic, 500'000'000, 2.0, ComposeFixture::sine(440, 0.5)}});
        QVERIFY(take.manifest.stream(QStringLiteral("mic")));
        AudioMixdown mix;
        mix.load(take, plan({{QStringLiteral("mic"), 0, false}}), whole());
        QVERIFY(mix.hasAudio());
        const Samples out = mix.renderAll();
        QCOMPARE(qint64(out.size() / 2), qint64(3 * kRate));
        QVERIFY(peak(out, 0.0, 0.49) < 1e-3);
        QVERIFY(peak(out, 0.55, 2.4) > 0.4);
        QVERIFY(peak(out, 2.55, 3.0) < 1e-3);
    }

    void cutsRemoveAudio()
    {
        const ComposeTake take = open({{QStringLiteral("mic"), TakeStream::Mic, 0, 3.0,
                                        [](double t) { return (t >= 1.0 && t < 2.0) ? 0.0f : float(0.5 * std::sin(2 * M_PI * 440 * t)); }}});
        const AudioMixPlan p = plan({{QStringLiteral("mic"), 0, false}});

        AudioMixdown full;
        full.load(take, p, whole());
        QVERIFY(rms(full.renderAll(), 1.2, 1.8) < 1e-3);

        AudioMixdown cut;
        cut.load(take, p, TimeMap({{0, 1 * kSec, 1.0}, {2 * kSec, 3 * kSec, 1.0}}));
        const Samples out = cut.renderAll();
        QCOMPARE(qint64(out.size() / 2), qint64(2 * kRate));
        for (double t = 0; t < 1.9; t += 0.1)
            QVERIFY2(rms(out, t, t + 0.1) > 0.2, qPrintable(QString::number(t)));
    }

    void gainAndMute()
    {
        const ComposeTake take = open({});
        const auto level = [&](const AudioMixPlan &p) {
            AudioMixdown mix;
            mix.load(take, p, whole());
            return peak(mix.renderAll(), 0.2, 2.8);
        };
        const double unity = level(plan({{QStringLiteral("mic"), 0, false}}));
        QVERIFY(unity > 0.45 && unity < 0.55);
        QVERIFY(std::abs(level(plan({{QStringLiteral("mic"), -6.0206, false}})) - unity / 2) < 0.02);
        QVERIFY(level(plan({{QStringLiteral("mic"), 0, true}})) < 1e-4);

        AudioMixdown both;
        both.load(take, plan({{QStringLiteral("mic"), 0, false}, {QStringLiteral("system"), 0, true}}), whole());
        const Samples out = both.renderAll();
        QVERIFY(tone(out, 440, 0.5, 2.5) > 0.45);
        QVERIFY(tone(out, 880, 0.5, 2.5) < 0.01);
    }

    void speedSegmentStretchesWithoutChangingPitch()
    {
        const ComposeTake take = open({{QStringLiteral("mic"), TakeStream::Mic, 0, 3.0, ComposeFixture::sine(440, 0.5)}});
        const AudioMixPlan p = plan({{QStringLiteral("mic"), 0, false}});

        AudioMixdown normal;
        normal.load(take, p, TimeMap({{0, 2 * kSec, 1.0}}));
        const Samples base = normal.renderAll();
        QCOMPARE(qint64(base.size() / 2), qint64(2 * kRate));

        AudioMixdown fast;
        fast.load(take, p, TimeMap({{0, 2 * kSec, 2.0}}));
        const Samples out = fast.renderAll();
        QCOMPARE(qint64(out.size() / 2), qint64(1 * kRate));
        QVERIFY(rms(out, 0.2, 0.8) > 0.25);
        const double ratio = double(zeroCrossings(out)) / (double(out.size()) / double(base.size()) * zeroCrossings(base));
        QVERIFY2(std::abs(ratio - 1.0) < 0.05, qPrintable(QString::number(ratio)));

        AudioMixdown slow;
        slow.load(take, p, TimeMap({{0, 1 * kSec, 0.5}}));
        QCOMPARE(qint64(slow.renderAll().size() / 2), qint64(2 * kRate));
    }

    void duckingLowersSystemWhileMicIsActive()
    {
        const ComposeTake take = open({
            {QStringLiteral("mic"), TakeStream::Mic, 0, 3.0,
             [](double t) { return (t >= 1.0 && t < 2.0) ? float(0.5 * std::sin(2 * M_PI * 440 * t)) : 0.0f; }},
            {QStringLiteral("system"), TakeStream::System, 0, 3.0, ComposeFixture::sine(880, 0.5)}});
        AudioMixPlan p = plan({{QStringLiteral("mic"), 0, false}, {QStringLiteral("system"), 0, false}});

        AudioMixdown plain;
        plain.load(take, p, whole());
        const double reference = tone(plain.renderAll(), 880, 1.3, 1.8);
        QVERIFY(reference > 0.45);

        p.duck = true;
        p.duckAmountDb = 12;
        p.duckAttackMs = 20;
        p.duckReleaseMs = 100;
        AudioMixdown ducked;
        ducked.load(take, p, whole());
        const Samples out = ducked.renderAll();
        const double during = tone(out, 880, 1.3, 1.8);
        QVERIFY2(std::abs(during / reference - std::pow(10.0, -12.0 / 20.0)) < 0.03, qPrintable(QString::number(during / reference)));
        QVERIFY(tone(out, 880, 0.2, 0.8) / reference > 0.97);
        QVERIFY(tone(out, 880, 2.4, 2.9) / reference > 0.97);

        p.duck = false;
        AudioMixdown off;
        off.load(take, p, whole());
        QVERIFY(std::abs(tone(off.renderAll(), 880, 1.3, 1.8) / reference - 1.0) < 1e-3);
    }

    void seekMatchesSequentialRead()
    {
        const ComposeTake take = open({});
        AudioMixPlan p = plan({{QStringLiteral("mic"), 0, false}, {QStringLiteral("system"), -3, false}});
        p.duck = true;
        const TimeMap map({{0, 1 * kSec, 1.0}, {1 * kSec, 2 * kSec, 1.0}});
        AudioMixdown mix;
        mix.load(take, p, map);
        const Samples all = mix.renderAll();
        mix.seekFrame(kRate / 2);
        Samples part(size_t(kRate) * 2);
        QCOMPARE(mix.read(part.data(), kRate), qint64(kRate));
        QVERIFY(std::equal(part.begin(), part.end(), all.begin() + kRate));
    }

    void deterministic()
    {
        const ComposeTake take = open({});
        AudioMixPlan p = plan({{QStringLiteral("mic"), 2.5, false}, {QStringLiteral("system"), -3, false}});
        p.duck = true;
        const TimeMap map({{0, 1 * kSec, 1.0}, {1'500'000'000, 2'500'000'000, 1.5}});
        AudioMixdown a;
        a.load(take, p, map);
        AudioMixdown b;
        b.load(take, p, map);
        const Samples x = a.renderAll();
        const Samples y = b.renderAll();
        QVERIFY(!x.empty());
        QCOMPARE(x.size(), y.size());
        QVERIFY(std::memcmp(x.data(), y.data(), x.size() * sizeof(float)) == 0);
        QVERIFY(std::memcmp(x.data(), a.renderAll().data(), x.size() * sizeof(float)) == 0);
    }
};

QTEST_MAIN(TestAudioMixdown)
#include "test_audio_mixdown.moc"
