#include <QtTest>

#include "stats/SessionReport.h"

#include <QJsonArray>
#include <QJsonDocument>

#include <algorithm>

using namespace Report;

namespace {

Sample sample(int t, double fps, double gpu, const QString& setup, double magpie = -1)
{
    Sample s;
    s.t = t;
    s.fps = fps;
    s.low1 = fps - 10;
    s.cpu = 5;
    s.gpu = gpu;
    s.magpieGpu = magpie;
    s.ramMb = 1000 + t;
    s.vramMb = 200;
    s.setup = setup;
    return s;
}

const QString kMagpie = QString::fromUtf8("Magpie FSR 1600 × 900 → 1920 × 1080");
const QString kNative = QString::fromUtf8("No scaler 1920 × 1080");

} // namespace

class TstReport : public QObject
{
    Q_OBJECT
private slots:
    void csvRoundTrip()
    {
        Sample s = sample(12, 59.6, 29.04, kMagpie, 6);
        s.percent = 120;
        s.onBattery = true;
        const auto back = sampleFromCsv(toCsv(s));
        QVERIFY(back);
        QCOMPARE(back->t, 12);
        QCOMPARE(back->fps, 59.6);
        QCOMPARE(back->gpu, 29.0);   // one decimal
        QCOMPARE(back->magpieGpu, 6.0);
        QCOMPARE(back->setup, kMagpie);
        QCOMPARE(back->percent, 120);
        QVERIFY(back->onBattery);

        Sample unknown;   // nothing measured: empty fields, back as -1
        unknown.setup = "a \"quoted\", setup";
        const auto u = sampleFromCsv(toCsv(unknown));
        QVERIFY(u);
        QCOMPARE(u->fps, -1.0);
        QCOMPARE(u->setup, unknown.setup);

        QVERIFY(!sampleFromCsv(samplesHeader()));
        QVERIFY(!sampleFromCsv("1,2,3"));
        const auto all = readSamples(samplesHeader() + "\n" + toCsv(s) + "\r\nbroken\n" + toCsv(s) + "\n");
        QCOMPARE(all.size(), std::size_t(2));
    }

    void setupNames()
    {
        using S = SetupState;
        QCOMPARE(setupName("Magpie FSR", S::Scaling, 1600, 900, 1920, 1080, 1600, 900), kMagpie);
        QCOMPARE(setupName("Magpie FSR", S::Paused, 0, 0, 0, 0, 1600, 900), QString("Magpie FSR paused"));
        QCOMPARE(setupName("Magpie FSR", S::Starting, 0, 0, 0, 0, 0, 0), QString("Magpie FSR starting"));
        QCOMPARE(setupName("None", S::Idle, 0, 0, 0, 0, 1920, 1080), kNative);
        QCOMPARE(setupName("Magpie FSR", S::Idle, 0, 0, 0, 0, 1920, 1080),
                 QString::fromUtf8("Magpie FSR not scaling 1920 × 1080"));
        QCOMPARE(setupName("None", S::Idle, 0, 0, 0, 0, 0, 0), QString("No scaler"));
    }

    void segmentsPerSetup()
    {
        std::vector<Sample> samples{sample(0, -1, 50, kNative), sample(1, 60, 30, kNative),
                                    sample(2, 58, 28, kMagpie, 6), sample(3, 60, 30, kMagpie, 8),
                                    sample(4, 62, 32, kNative)};
        const auto segs = segmentsOf(samples);
        QCOMPARE(segs.size(), std::size_t(2));
        QCOMPARE(segs[0].setup, kNative);   // first seen first
        QCOMPARE(segs[0].seconds, 3);
        QCOMPARE(segs[0].fpsAvg, 61.0);     // the unknown FPS is left out
        QCOMPARE(segs[0].gpuPeak, 50.0);
        QCOMPARE(segs[0].magpieGpuAvg, -1.0);
        QCOMPARE(segs[1].fpsAvg, 59.0);
        QCOMPARE(segs[1].magpieGpuAvg, 7.0);
        QCOMPARE(segs[1].ramPeakMb, 1003.0);

        const Segment all = overallOf(samples);
        QCOMPARE(all.seconds, 5);
        QCOMPARE(all.fpsAvg, 60.0);
    }

    void sessionJsonAndCsv()
    {
        Session meta;
        meta.game = "TEKKEN7FRR2";
        meta.exeName = "TekkenGame-Win64-Shipping.exe";
        meta.start = QDateTime(QDate(2026, 10, 21), QTime(1, 2, 47));
        meta.end = meta.start.addSecs(302);
        meta.gpuName = "NVIDIA GeForce GTX 1650";
        meta.samplesFile = "20261021-010247-samples.csv";
        meta.warnings = {{"Integrated GPU", 125}};
        meta.actions = {{4, "Borderless 1080P (Mon 1)"}, {61, "Focus restored"}};
        meta.place = "Laptop, on the TV";
        meta.system = {"Intel(R) Core(TM) i5-10300H CPU @ 2.50GHz", 8, 16234.5, "Windows 11 Version 25H2",
                       "32.0.16.1742"};
        meta.frames = frameStats({16.6f, 16.7f, 16.8f, 33.4f});
        meta.windows = {{2, 0, -1080, 1920, 1080, "Borderless full screen", 250}, {1, 16, 16, 1296, 759, "Windowed", 40}};
        meta.monitorScale = 125;
        meta.hdr = "off";
        meta.gpuSetting = "High performance";
        meta.powerPlan = "Balanced";
        meta.powerMode = "Best performance";
        Sample onBattery = sample(1, 58, 28, kMagpie, 6);
        onBattery.onBattery = true;
        const Session s = summarize(meta, {sample(0, 60, 30, kNative), onBattery});
        QCOMPARE(s.batterySeconds, 1);

        const QJsonObject o = toJson(s);
        QCOMPARE(o["schemaVersion"].toInt(), kSchemaVersion);
        QCOMPARE(o["secondsPlayed"].toInt(), 302);
        QVERIFY(!o.contains("steamAppId"));
        const QString text = QString::fromUtf8(QJsonDocument(o).toJson());
        QVERIFY(!text.contains("Users"));   // nothing private: no paths at all
        const auto back = sessionFromJson(o);
        QVERIFY(back);
        QCOMPARE(back->game, s.game);
        QCOMPARE(back->start, s.start);
        QCOMPARE(back->segments.size(), std::size_t(2));
        QCOMPARE(back->segments[1].magpieGpuAvg, 6.0);
        QCOMPARE(back->segments[0].magpieGpuAvg, -1.0);   // not written, read back as unknown
        QCOMPARE(back->warnings, s.warnings);
        QCOMPARE(back->actions, s.actions);
        QCOMPARE(back->place, s.place);
        QCOMPARE(back->system.cpu, s.system.cpu);
        QCOMPARE(back->system.threads, 8);
        QCOMPARE(back->system.ramMb, 16234.5);
        QCOMPARE(back->system.gpuDriver, QString("32.0.16.1742"));
        QCOMPARE(back->frames.frames, qint64(4));
        QCOMPARE(back->frames.worstMs, 33.4);
        QCOMPARE(back->windows, s.windows);
        QCOMPARE(back->monitorScale, 125);
        QCOMPARE(back->hdr, QString("off"));
        QCOMPARE(back->gpuSetting, QString("High performance"));
        QCOMPARE(back->powerPlan, QString("Balanced"));
        QCOMPARE(back->powerMode, QString("Best performance"));
        QCOMPARE(back->batterySeconds, 1);
        QVERIFY(!sessionFromJson(QJsonObject{}));

        // a schema 1 file: warnings as plain texts, no frames / system / actions
        QJsonObject old = o;
        old["schemaVersion"] = 1;
        old["warnings"] = QJsonArray{"Integrated GPU"};
        old.remove("frames");
        old.remove("system");
        old.remove("actions");
        old.remove("place");
        const auto v1 = sessionFromJson(old);
        QVERIFY(v1);
        QCOMPARE(v1->warnings, (std::vector<Warned>{{"Integrated GPU", 0}}));
        QCOMPARE(v1->frames.frames, qint64(0));
        QCOMPARE(v1->frames.p99Ms, -1.0);
        QVERIFY(v1->actions.empty());

        const QString line = sessionsCsvLine(s);
        QVERIFY(line.startsWith("2026-10-21T01:02:47,2026-10-21T01:07:49,\"TEKKEN7FRR2\""));
        QVERIFY(line.contains(QString::fromUtf8("No scaler 1920 × 1080 | Magpie FSR")));
        QCOMPARE(line.count(',') - s.gpuName.count(',') - s.place.count(','), sessionsHeader().count(','));
    }

    void frameTimePercentiles()
    {
        QCOMPARE(frameStats({}).frames, qint64(0));
        QCOMPARE(frameStats({}).p99Ms, -1.0);
        QCOMPARE(frameStats({0.0f, -1.0f}).frames, qint64(0));   // nothing usable

        // 1000 frames: 990 of 10 ms, 9 of 20 ms, one of 100 ms
        std::vector<float> frames(990, 10.0f);
        frames.insert(frames.end(), 9, 20.0f);
        frames.push_back(100.0f);
        const FrameStats f = frameStats(frames);
        QCOMPARE(f.frames, qint64(1000));
        QCOMPARE(f.p50Ms, 10.0);
        QCOMPARE(f.p95Ms, 10.0);
        QCOMPARE(f.p99Ms, 10.0);      // 990 of 1000 are at 10 ms
        QCOMPARE(f.p999Ms, 20.0);
        QCOMPARE(f.worstMs, 100.0);
        QCOMPARE(f.avgMs, (9900.0 + 180.0 + 100.0) / 1000);
        QCOMPARE(f.low1Fps, 1000.0 * 10 / (100.0 + 9 * 20.0));   // the slowest 10 frames
        QCOMPARE(f.low01Fps, 10.0);                             // the slowest one: 100 ms
        QCOMPARE(frameStats({20.0f}).low01Fps, 50.0);           // always at least one frame
    }

    void gameWindows()
    {
        QCOMPARE(windowMode(true, false, false, 100), QString("Borderless full screen"));
        QCOMPARE(windowMode(false, true, false, 100), QString("Maximized"));
        QCOMPARE(windowMode(false, false, false, 100), QString("Windowed"));
        QCOMPARE(windowMode(true, false, true, 50), QString("Downscaled view 50 %"));   // the view comes first
        QCOMPARE(windowMode(false, false, true, 0), QString("Downscaled view"));

        std::vector<GameWindow> windows;
        const GameWindow small{1, 16, 16, 1296, 759, "Windowed", 0};
        const GameWindow full{2, 0, -1080, 1920, 1080, "Borderless full screen", 0};
        countWindow(windows, small);
        countWindow(windows, full);
        countWindow(windows, full);
        countWindow(windows, small);
        countWindow(windows, full);
        QCOMPARE(windows.size(), std::size_t(2));
        QCOMPARE(windows[0].seconds, 2);   // first seen first, the seconds added up
        QCOMPARE(windows[1].seconds, 3);
        QCOMPARE(windowText(windows[1]),
                 QString::fromUtf8("1920 × 1080 at 0, -1080 on monitor 2, borderless full screen"));
        QCOMPARE(windowText({0, 5, 6, 800, 600, {}, 0}), QString::fromUtf8("800 × 600 at 5, 6"));

        Session s;
        const auto row = [](const Session& session) {
            for (const Row& r : detailRows(session)) {
                if (r.label == "Game window")
                    return r.value;
            }
            return QString("missing");
        };
        QCOMPARE(row(s), QString("-"));
        s.windows = {windows[1]};
        QCOMPARE(row(s), windowText(windows[1]));
        s.windows = windows;   // the one seen longest, and that there were more
        QCOMPARE(row(s), windowText(windows[1]) + " (3 s of the time, 1 other)");

        for (int i = 0; i < kMaxWindows + 5; ++i)   // a window dragged around: no endless list
            countWindow(windows, {1, i, 0, 100, 100, "Windowed", 0});
        QCOMPARE(windows.size(), std::size_t(kMaxWindows));
    }

    void durations()
    {
        QCOMPARE(duration(45), QString("45 s"));
        QCOMPARE(duration(125), QString("2 min 5 s"));
        QCOMPARE(duration(120), QString("2 min"));
        QCOMPARE(duration(3725), QString("1 h 2 min"));
        QCOMPARE(duration(-3), QString("0 s"));
    }

    void detailsAndComparison()
    {
        Session a;
        a.start = QDateTime(QDate(2026, 10, 21), QTime(1, 2));
        a.end = a.start.addSecs(125);
        a.overall.fpsAvg = 50;
        a.overall.gpuAvg = 30;
        a.frames = frameStats({20.0f, 20.0f, 40.0f});
        a.warnings = {{"On battery", 65}, {"Old one", 0}};
        Session b = a;
        b.place = "Desk";
        b.overall.fpsAvg = 60;
        b.overall.gpuAvg = 45;
        b.frames = frameStats({10.0f, 10.0f, 20.0f});
        b.warnings.clear();

        const auto rows = detailRows(a);
        const auto row = [&](const QString& label) {
            const auto it = std::find_if(rows.begin(), rows.end(), [&](const Row& r) { return r.label == label; });
            return it == rows.end() ? Row{} : *it;
        };
        QCOMPARE(row("Played").value, QString("2 min 5 s"));
        QCOMPARE(row("Played on").value, QString("-"));
        QCOMPARE(row("Average FPS").value, QString("50.0"));
        QCOMPARE(row("Slowest frame").value, QString("40.0 ms"));
        QCOMPARE(row("0.1 % low").value, QString("25.0 FPS"));
        QCOMPARE(row("Processor").value, QString("-"));
        QCOMPARE(row("Monitor").value, QString("-"));
        QCOMPARE(row("Graphics setting").value, QString("-"));
        QCOMPARE(row("Power").value, QString("-"));   // no samples: not even mains or battery

        Session shown = a;
        shown.monitor = QString::fromUtf8("1920 × 1080 · 60 Hz");
        shown.monitorScale = 125;
        shown.hdr = "not supported";
        shown.gpuSetting = "High performance";
        shown.powerPlan = "Balanced";
        shown.powerMode = "Best performance";
        shown.overall.seconds = 200;
        const auto value = [](const Session& s, const QString& label) {
            for (const Row& r : detailRows(s)) {
                if (r.label == label)
                    return r.value;
            }
            return QString();
        };
        QCOMPARE(value(shown, "Monitor"), QString::fromUtf8("1920 × 1080 · 60 Hz, scale 125 %, HDR not supported"));
        QCOMPARE(value(shown, "Graphics setting"), QString("High performance"));
        QCOMPARE(value(shown, "Power"), QString("Balanced, Best performance, on mains power"));
        shown.batterySeconds = 50;
        QCOMPARE(value(shown, "Power"), QString("Balanced, Best performance, on battery 25 % of the time"));
        shown.batterySeconds = 200;
        shown.powerMode.clear();
        QCOMPARE(value(shown, "Power"), QString("Balanced, on battery"));
        shown.batterySeconds = 1;
        QCOMPARE(value(shown, "Power"), QString("Balanced, on battery 1 % of the time"));   // never "0 %"
        QCOMPARE(row("Warnings").value, QString("On battery (1 min 5 s); Old one"));
        QCOMPARE(detailRows(b).size(), rows.size());   // the same lines, whatever is known

        const auto compared = compareSessions(a, b);
        QCOMPARE(compared.size(), rows.size());
        const auto line = [&](const QString& label) {
            const auto it = std::find_if(compared.begin(), compared.end(),
                                         [&](const CompareRow& r) { return r.label == label; });
            return it == compared.end() ? CompareRow{} : *it;
        };
        QCOMPARE(line("Average FPS").change, QString("+20 %"));
        QCOMPARE(line("Average FPS").verdict, 1);
        QCOMPARE(line("Slowest frame").change, QString("-50 %"));
        QCOMPARE(line("Slowest frame").verdict, 1);       // a shorter frame is better
        QCOMPARE(line("GPU, average").change, QString("+50 %"));
        QCOMPARE(line("GPU, average").verdict, 0);        // more GPU is neither
        QCOMPARE(line("Played").change, QString());
        QCOMPARE(line("Played on").b, QString("Desk"));
        QCOMPARE(line("Warnings").b, QString("none"));
        QCOMPARE(compareSessions(b, a)[4].verdict, -1);   // the other way round: worse
        QCOMPARE(compareSessions(a, a)[4].change, QString("same"));
    }

    void folderNames()
    {
        QCOMPARE(folderName("TEKKEN7FRR2"), QString("TEKKEN7FRR2"));
        QCOMPARE(folderName("Silent Hill: f"), QString("Silent Hill_ f"));
        QCOMPARE(folderName("a/b\\c?"), QString("a_b_c_"));
        QCOMPARE(folderName("  game.  "), QString("game"));
        QCOMPARE(folderName(""), QString("game"));
    }

    void compareAcrossSessions()
    {
        Session first;
        first.start = QDateTime(QDate(2026, 10, 20), QTime(10, 0));
        Segment n1;
        n1.setup = kNative;
        n1.seconds = 100;
        n1.fpsAvg = 60;
        n1.gpuAvg = 30;
        first.segments = {n1};
        Session second;
        second.start = QDateTime(QDate(2026, 10, 21), QTime(10, 0));
        Segment m;
        m.setup = kMagpie;
        m.seconds = 50;
        m.fpsAvg = 58;
        m.gpuAvg = 28;
        m.magpieGpuAvg = 6;
        Segment n2 = n1;
        n2.seconds = 300;
        n2.fpsAvg = 40;
        second.segments = {m, n2};

        const auto setups = compareSetups({second, first});   // any order in: sorted by start
        QCOMPARE(setups.size(), std::size_t(2));
        QCOMPARE(setups[0].setup, kNative);
        QCOMPARE(setups[0].seconds, 400);
        QCOMPARE(setups[0].fpsAvg, 45.0);   // (60*100 + 40*300) / 400
        QCOMPARE(setups[0].magpieGpuAvg, -1.0);
        QCOMPARE(setups[1].magpieGpuAvg, 6.0);
    }

    void comparisonJson()
    {
        Comparison c;
        c.time = QDateTime(QDate(2026, 10, 21), QTime(2, 0));
        c.game = "TEKKEN7FRR2";
        c.setup = kMagpie;
        c.sourceW = 1600;
        c.sourceH = 900;
        c.destW = 1920;
        c.destH = 1080;
        c.sharpBilinear = 10;
        c.sharpScaled = 12.345;
        c.gainPercent = gainPercent(c.sharpScaled, c.sharpBilinear);
        c.image = "compare-20261021-020000.png";
        const auto back = comparisonFromJson(toJson(c));
        QVERIFY(back);
        QCOMPARE(back->destH, 1080);
        QCOMPARE(back->sharpScaled, 12.35);
        QCOMPARE(back->gainPercent, 23.5);
        QVERIFY(!comparisonFromJson(QJsonObject{}));
    }

    void sharpnessMeasuresEdges()
    {
        const int w = 32, h = 32;
        std::vector<unsigned char> flat(w * h, 128);
        QCOMPARE(sharpness(flat, w, h), 0.0);

        std::vector<unsigned char> hard(w * h), soft(w * h);
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                hard[y * w + x] = x < 16 ? 0 : 255;                              // a hard edge
                soft[y * w + x] = static_cast<unsigned char>(std::clamp((x - 12) * 32, 0, 255));   // a ramp
            }
        }
        // the same change from black to white: hard in one step, soft over eight pixels
        QVERIFY(sharpness(hard, w, h) > 1.5 * sharpness(soft, w, h));
        QVERIFY(sharpness(soft, w, h) > 0);
        QCOMPARE(sharpness(hard, 2, 2), 0.0);   // too small
        QCOMPARE(gainPercent(12, 10), 20.0);
        QCOMPARE(gainPercent(5, 0), 0.0);
    }
};

QTEST_APPLESS_MAIN(TstReport)
#include "tst_report.moc"
