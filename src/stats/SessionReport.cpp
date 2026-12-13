#include "SessionReport.h"

#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace Report {

namespace {

const QString kTimes = QString::fromUtf8(" × ");
const QString kArrow = QString::fromUtf8(" → ");

QString number(double v)
{
    return v < 0 ? QString() : QString::number(v, 'f', 1);
}

double parseNumber(const QString& text)
{
    bool ok = false;
    const double v = text.toDouble(&ok);
    return ok ? v : -1;
}

QString quoted(const QString& text)
{
    QString t = text;
    return '"' + t.replace('"', "\"\"") + '"';
}

// One CSV line into its fields ("..." may hold commas and "" for a quote).
QStringList splitCsv(const QString& line)
{
    QStringList out;
    QString field;
    bool inQuotes = false;
    for (int i = 0; i < line.size(); ++i) {
        const QChar c = line[i];
        if (inQuotes) {
            if (c == '"' && i + 1 < line.size() && line[i + 1] == '"') {
                field += '"';
                ++i;
            } else if (c == '"') {
                inQuotes = false;
            } else {
                field += c;
            }
        } else if (c == '"') {
            inQuotes = true;
        } else if (c == ',') {
            out << field;
            field.clear();
        } else {
            field += c;
        }
    }
    out << field;
    return out;
}

// Running figures for one setup.
struct Totals
{
    Segment seg;
    double fps = 0, low1 = 0, gpu = 0, magpie = 0, cpu = 0;
    int nFps = 0, nLow1 = 0, nGpu = 0, nMagpie = 0, nCpu = 0;

    void add(const Sample& s)
    {
        ++seg.seconds;
        seg.percent = s.percent;
        const auto sum = [](double v, double& total, int& n) {
            if (v >= 0) {
                total += v;
                ++n;
            }
        };
        sum(s.fps, fps, nFps);
        sum(s.low1, low1, nLow1);
        sum(s.gpu, gpu, nGpu);
        sum(s.magpieGpu, magpie, nMagpie);
        sum(s.cpu, cpu, nCpu);
        seg.gpuPeak = std::max(seg.gpuPeak, s.gpu);
        seg.cpuPeak = std::max(seg.cpuPeak, s.cpu);
        seg.ramPeakMb = std::max(seg.ramPeakMb, s.ramMb);
        seg.vramPeakMb = std::max(seg.vramPeakMb, s.vramMb);
    }

    Segment result() const
    {
        Segment s = seg;
        const auto avg = [](double total, int n) { return n ? total / n : -1.0; };
        s.fpsAvg = avg(fps, nFps);
        s.low1Avg = avg(low1, nLow1);
        s.gpuAvg = avg(gpu, nGpu);
        s.magpieGpuAvg = avg(magpie, nMagpie);
        s.cpuAvg = avg(cpu, nCpu);
        return s;
    }
};

void put(QJsonObject& o, const char* key, double v)
{
    if (v >= 0)
        o[key] = std::round(v * 10) / 10;
}

void put2(QJsonObject& o, const char* key, double v)   // two decimals: frame times
{
    if (v >= 0)
        o[key] = std::round(v * 100) / 100;
}

double take(const QJsonObject& o, const char* key)
{
    return o.contains(key) ? o[key].toDouble(-1) : -1;
}

QJsonObject toJson(const Segment& s)
{
    QJsonObject o;
    o["setup"] = s.setup;
    o["seconds"] = s.seconds;
    o["scalePercent"] = s.percent;
    put(o, "fpsAvg", s.fpsAvg);
    put(o, "fps1LowAvg", s.low1Avg);
    put(o, "gpuAvg", s.gpuAvg);
    put(o, "gpuPeak", s.gpuPeak);
    put(o, "magpieGpuAvg", s.magpieGpuAvg);
    put(o, "cpuAvg", s.cpuAvg);
    put(o, "cpuPeak", s.cpuPeak);
    put(o, "ramPeakMb", s.ramPeakMb);
    put(o, "vramPeakMb", s.vramPeakMb);
    return o;
}

Segment segmentFromJson(const QJsonObject& o)
{
    Segment s;
    s.setup = o["setup"].toString();
    s.seconds = o["seconds"].toInt();
    s.percent = o["scalePercent"].toInt(100);
    s.fpsAvg = take(o, "fpsAvg");
    s.low1Avg = take(o, "fps1LowAvg");
    s.gpuAvg = take(o, "gpuAvg");
    s.gpuPeak = take(o, "gpuPeak");
    s.magpieGpuAvg = take(o, "magpieGpuAvg");
    s.cpuAvg = take(o, "cpuAvg");
    s.cpuPeak = take(o, "cpuPeak");
    s.ramPeakMb = take(o, "ramPeakMb");
    s.vramPeakMb = take(o, "vramPeakMb");
    return s;
}

} // namespace

QString samplesHeader()
{
    return "t,fps,fps_1low,cpu,gpu,magpie_gpu,ram_mb,vram_mb,setup,scale_percent,on_battery";
}

QString toCsv(const Sample& s)
{
    return QStringList{QString::number(s.t), number(s.fps), number(s.low1), number(s.cpu), number(s.gpu),
                       number(s.magpieGpu), number(s.ramMb), number(s.vramMb), quoted(s.setup),
                       QString::number(s.percent), s.onBattery ? "1" : "0"}
        .join(',');
}

std::optional<Sample> sampleFromCsv(const QString& line)
{
    const QStringList f = splitCsv(line.trimmed());
    if (f.size() < 11)
        return std::nullopt;
    bool ok = false;
    Sample s;
    s.t = f[0].toInt(&ok);
    if (!ok)
        return std::nullopt;   // the header, or a broken line
    s.fps = parseNumber(f[1]);
    s.low1 = parseNumber(f[2]);
    s.cpu = parseNumber(f[3]);
    s.gpu = parseNumber(f[4]);
    s.magpieGpu = parseNumber(f[5]);
    s.ramMb = parseNumber(f[6]);
    s.vramMb = parseNumber(f[7]);
    s.setup = f[8];
    s.percent = f[9].toInt();
    s.onBattery = f[10] == "1";
    return s;
}

std::vector<Sample> readSamples(const QString& csvText)
{
    std::vector<Sample> out;
    for (const QString& line : csvText.split('\n', Qt::SkipEmptyParts)) {
        if (auto s = sampleFromCsv(line))
            out.push_back(*s);
    }
    return out;
}

QString setupName(const QString& scaler, SetupState state, int fromW, int fromH, int toW, int toH, int windowW,
                  int windowH)
{
    if (state == SetupState::Paused)
        return scaler + " paused";
    if (state == SetupState::Starting)
        return scaler + " starting";
    if (state == SetupState::Scaling)
        return scaler + " " + QString::number(fromW) + kTimes + QString::number(fromH) + kArrow
               + QString::number(toW) + kTimes + QString::number(toH);
    const QString size = windowW > 0 && windowH > 0 ? " " + QString::number(windowW) + kTimes + QString::number(windowH)
                                                    : QString();
    if (scaler.isEmpty() || scaler == "None")
        return "No scaler" + size;
    return scaler + " not scaling" + size;
}

std::vector<Segment> segmentsOf(const std::vector<Sample>& samples)
{
    std::vector<Totals> totals;
    for (const Sample& s : samples) {
        auto it = std::find_if(totals.begin(), totals.end(), [&](const Totals& t) { return t.seg.setup == s.setup; });
        if (it == totals.end()) {
            totals.push_back({});
            totals.back().seg.setup = s.setup;
            it = totals.end() - 1;
        }
        it->add(s);
    }
    std::vector<Segment> out;
    for (const Totals& t : totals)
        out.push_back(t.result());
    return out;
}

Segment overallOf(const std::vector<Sample>& samples)
{
    Totals t;
    t.seg.setup = "Whole session";
    for (const Sample& s : samples)
        t.add(s);
    Segment s = t.result();
    s.percent = 100;
    return s;
}

Session summarize(Session meta, const std::vector<Sample>& samples)
{
    meta.batterySeconds = int(std::count_if(samples.begin(), samples.end(), [](const Sample& s) { return s.onBattery; }));
    meta.segments = segmentsOf(samples);
    meta.overall = overallOf(samples);
    return meta;
}

QJsonObject toJson(const Session& s)
{
    QJsonObject o;
    o["schemaVersion"] = kSchemaVersion;
    o["game"] = s.game;
    o["exeName"] = s.exeName;
    if (s.steamAppId)
        o["steamAppId"] = qint64(s.steamAppId);
    o["start"] = s.start.toString(Qt::ISODate);
    o["end"] = s.end.toString(Qt::ISODate);
    o["secondsPlayed"] = qint64(s.start.secsTo(s.end));
    o["appVersion"] = s.appVersion;
    o["gpu"] = s.gpuName;
    o["monitor"] = s.monitor;
    if (s.monitorScale > 0)
        o["monitorScalePercent"] = s.monitorScale;
    if (!s.hdr.isEmpty())
        o["hdr"] = s.hdr;
    if (!s.gpuSetting.isEmpty())
        o["gpuSetting"] = s.gpuSetting;
    QJsonObject power;
    if (!s.powerPlan.isEmpty())
        power["plan"] = s.powerPlan;
    if (!s.powerMode.isEmpty())
        power["mode"] = s.powerMode;
    power["batterySeconds"] = s.batterySeconds;
    o["power"] = power;
    o["samplesFile"] = s.samplesFile;
    if (!s.place.isEmpty())
        o["place"] = s.place;

    QJsonObject system;
    if (!s.system.cpu.isEmpty())
        system["cpu"] = s.system.cpu;
    if (s.system.threads > 0)
        system["threads"] = s.system.threads;
    put(system, "ramMb", s.system.ramMb);
    if (!s.system.os.isEmpty())
        system["os"] = s.system.os;
    if (!s.system.gpuDriver.isEmpty())
        system["gpuDriver"] = s.system.gpuDriver;
    o["system"] = system;

    QJsonObject frames;
    frames["count"] = s.frames.frames;
    put2(frames, "avgMs", s.frames.avgMs);
    put2(frames, "p50Ms", s.frames.p50Ms);
    put2(frames, "p95Ms", s.frames.p95Ms);
    put2(frames, "p99Ms", s.frames.p99Ms);
    put2(frames, "p999Ms", s.frames.p999Ms);
    put2(frames, "worstMs", s.frames.worstMs);
    put(frames, "fps1Low", s.frames.low1Fps);
    put(frames, "fps01Low", s.frames.low01Fps);
    o["frames"] = frames;

    QJsonArray warnings;
    for (const Warned& w : s.warnings)
        warnings.append(QJsonObject{{"text", w.text}, {"seconds", w.seconds}});
    o["warnings"] = warnings;
    QJsonArray actions;
    for (const Action& a : s.actions)
        actions.append(QJsonObject{{"t", a.t}, {"text", a.text}});
    o["actions"] = actions;
    QJsonArray windows;
    for (const GameWindow& w : s.windows)
        windows.append(QJsonObject{{"monitor", w.monitor}, {"x", w.x}, {"y", w.y}, {"width", w.w}, {"height", w.h},
                                   {"mode", w.mode}, {"seconds", w.seconds}});
    o["windows"] = windows;
    QJsonArray segments;
    for (const Segment& seg : s.segments)
        segments.append(toJson(seg));
    o["setups"] = segments;
    o["overall"] = toJson(s.overall);
    return o;
}

std::optional<Session> sessionFromJson(const QJsonObject& o)
{
    if (o["schemaVersion"].toInt() < 1 || o["game"].toString().isEmpty())
        return std::nullopt;
    Session s;
    s.game = o["game"].toString();
    s.exeName = o["exeName"].toString();
    s.steamAppId = quint32(o["steamAppId"].toInteger());
    s.start = QDateTime::fromString(o["start"].toString(), Qt::ISODate);
    s.end = QDateTime::fromString(o["end"].toString(), Qt::ISODate);
    s.appVersion = o["appVersion"].toString();
    s.gpuName = o["gpu"].toString();
    s.monitor = o["monitor"].toString();
    s.monitorScale = o["monitorScalePercent"].toInt();
    s.hdr = o["hdr"].toString();
    s.gpuSetting = o["gpuSetting"].toString();
    const QJsonObject power = o["power"].toObject();
    s.powerPlan = power["plan"].toString();
    s.powerMode = power["mode"].toString();
    s.batterySeconds = power["batterySeconds"].toInt();
    s.samplesFile = o["samplesFile"].toString();
    s.place = o["place"].toString();
    const QJsonObject system = o["system"].toObject();
    s.system.cpu = system["cpu"].toString();
    s.system.threads = system["threads"].toInt();
    s.system.ramMb = take(system, "ramMb");
    s.system.os = system["os"].toString();
    s.system.gpuDriver = system["gpuDriver"].toString();
    const QJsonObject frames = o["frames"].toObject();
    s.frames.frames = frames["count"].toInteger();
    s.frames.avgMs = take(frames, "avgMs");
    s.frames.p50Ms = take(frames, "p50Ms");
    s.frames.p95Ms = take(frames, "p95Ms");
    s.frames.p99Ms = take(frames, "p99Ms");
    s.frames.p999Ms = take(frames, "p999Ms");
    s.frames.worstMs = take(frames, "worstMs");
    s.frames.low1Fps = take(frames, "fps1Low");
    s.frames.low01Fps = take(frames, "fps01Low");
    for (const auto& w : o["warnings"].toArray()) {
        if (w.isString())   // schema 1: the text only
            s.warnings.push_back({w.toString(), 0});
        else
            s.warnings.push_back({w.toObject()["text"].toString(), w.toObject()["seconds"].toInt()});
    }
    for (const auto& a : o["actions"].toArray())
        s.actions.push_back({a.toObject()["t"].toInt(), a.toObject()["text"].toString()});
    for (const auto& v : o["windows"].toArray()) {
        const QJsonObject w = v.toObject();
        s.windows.push_back({w["monitor"].toInt(), w["x"].toInt(), w["y"].toInt(), w["width"].toInt(),
                             w["height"].toInt(), w["mode"].toString(), w["seconds"].toInt()});
    }
    for (const auto& seg : o["setups"].toArray())
        s.segments.push_back(segmentFromJson(seg.toObject()));
    s.overall = segmentFromJson(o["overall"].toObject());
    return s;
}

QString sessionsHeader()
{
    return "start,end,game,exe,seconds,setups,fps_avg,fps_1low_avg,gpu_avg,magpie_gpu_avg,cpu_avg,ram_peak_mb,"
           "vram_peak_mb,gpu,place,fps_01low,frame_p99_ms";
}

QString sessionsCsvLine(const Session& s)
{
    QStringList setups;
    for (const Segment& seg : s.segments)
        setups << seg.setup;
    const Segment& o = s.overall;
    return QStringList{s.start.toString(Qt::ISODate), s.end.toString(Qt::ISODate), quoted(s.game),
                       quoted(s.exeName), QString::number(s.start.secsTo(s.end)), quoted(setups.join(" | ")),
                       number(o.fpsAvg), number(o.low1Avg), number(o.gpuAvg), number(o.magpieGpuAvg),
                       number(o.cpuAvg), number(o.ramPeakMb), number(o.vramPeakMb), quoted(s.gpuName),
                       quoted(s.place), number(s.frames.low01Fps), number(s.frames.p99Ms)}
        .join(',');
}

FrameStats frameStats(std::vector<float> frameMs)
{
    FrameStats out;
    frameMs.erase(std::remove_if(frameMs.begin(), frameMs.end(), [](float f) { return !(f > 0); }), frameMs.end());
    if (frameMs.empty())
        return out;
    std::sort(frameMs.begin(), frameMs.end());
    const size_t n = frameMs.size();
    double sum = 0;
    for (float f : frameMs)
        sum += f;
    // nearest rank: the smallest frame time that at least p of the frames stay under
    const auto percentile = [&](double p) {
        const size_t rank = size_t(std::ceil(p * double(n) - 1e-9));   // 0.999 * 1000 must stay 999
        return double(frameMs[std::clamp<size_t>(rank, 1, n) - 1]);
    };
    // as Stats::frameRate: the frame rate over the slowest share of the frames (at least one)
    const auto low = [&](size_t divisor) {
        const size_t slowest = std::max<size_t>(1, n / divisor);
        double slowSum = 0;
        for (size_t i = n - slowest; i < n; ++i)
            slowSum += frameMs[i];
        return 1000.0 * double(slowest) / slowSum;
    };
    out.frames = qint64(n);
    out.avgMs = sum / double(n);
    out.p50Ms = percentile(0.50);
    out.p95Ms = percentile(0.95);
    out.p99Ms = percentile(0.99);
    out.p999Ms = percentile(0.999);
    out.worstMs = frameMs.back();
    out.low1Fps = low(100);
    out.low01Fps = low(1000);
    return out;
}

QString windowMode(bool fullScreen, bool maximized, bool downscaledView, int viewPercent)
{
    if (downscaledView)
        return viewPercent > 0 ? QString("Downscaled view %1 %").arg(viewPercent) : QString("Downscaled view");
    return fullScreen ? "Borderless full screen" : maximized ? "Maximized" : "Windowed";
}

void countWindow(std::vector<GameWindow>& windows, GameWindow now)
{
    const auto it = std::find_if(windows.begin(), windows.end(), [&](const GameWindow& w) { return w.sameAs(now); });
    if (it != windows.end()) {
        ++it->seconds;
    } else if (int(windows.size()) < kMaxWindows) {
        now.seconds = 1;
        windows.push_back(now);
    }
}

QString windowText(const GameWindow& w)
{
    QString text = QString::number(w.w) + kTimes + QString::number(w.h) + QString(" at %1, %2").arg(w.x).arg(w.y);
    if (w.monitor > 0)
        text += QString(" on monitor %1").arg(w.monitor);
    if (!w.mode.isEmpty())
        text += ", " + w.mode.left(1).toLower() + w.mode.mid(1);
    return text;
}

QString duration(qint64 seconds)
{
    seconds = std::max<qint64>(0, seconds);
    if (seconds >= 3600)
        return QString("%1 h %2 min").arg(seconds / 3600).arg(seconds % 3600 / 60);
    if (seconds >= 60)
        return seconds % 60 ? QString("%1 min %2 s").arg(seconds / 60).arg(seconds % 60)
                            : QString("%1 min").arg(seconds / 60);
    return QString("%1 s").arg(seconds);
}

std::vector<Row> detailRows(const Session& s)
{
    const QString none = "-";
    const auto text = [&](const QString& t) { return t.isEmpty() ? none : t; };
    // a measured value: its text with the unit, the number to compare, and which way is better
    const auto value = [&](const QString& label, double v, const QString& unit, int decimals, int better) {
        return Row{label, v < 0 ? none : QString::number(v, 'f', decimals) + unit, v, better};
    };
    QStringList setups;
    for (const Segment& seg : s.segments)
        setups << seg.setup;
    QStringList warnings;
    for (const Warned& w : s.warnings)
        warnings << (w.seconds > 0 ? w.text + " (" + duration(w.seconds) + ")" : w.text);
    const qint64 played = s.start.isValid() && s.end.isValid() ? s.start.secsTo(s.end) : -1;
    const Segment& o = s.overall;
    const FrameStats& f = s.frames;

    // the window as it was the longest (the first of those), and how many other states there were
    QString window;
    if (!s.windows.empty()) {
        const auto longest = std::max_element(s.windows.begin(), s.windows.end(),
                                              [](const GameWindow& a, const GameWindow& b) { return a.seconds < b.seconds; });
        window = windowText(*longest);
        if (s.windows.size() > 1)
            window += QString(" (%1 of the time, %2 other)").arg(duration(longest->seconds)).arg(s.windows.size() - 1);
    }

    QStringList monitor;
    if (!s.monitor.isEmpty())
        monitor << s.monitor;
    if (s.monitorScale > 0)
        monitor << QString("scale %1 %").arg(s.monitorScale);
    if (!s.hdr.isEmpty())
        monitor << "HDR " + s.hdr;
    // the plan and the mode, and how much of the session ran on battery (known from the samples)
    QStringList power;
    if (!s.powerPlan.isEmpty())
        power << s.powerPlan;
    if (!s.powerMode.isEmpty())
        power << s.powerMode;
    if (o.seconds > 0) {
        const int share = int(std::lround(100.0 * s.batterySeconds / o.seconds));
        power << (s.batterySeconds == 0 ? QString("on mains power")
                  : share >= 100        ? QString("on battery")
                                        : QString("on battery %1 % of the time").arg(std::max(1, share)));
    }

    return {
        {"Started", text(s.start.toString("yyyy-MM-dd HH:mm"))},
        {"Played", played < 0 ? none : duration(played)},
        {"Played on", text(s.place)},
        {"Setups", text(setups.join(", "))},
        value("Average FPS", o.fpsAvg, {}, 1, +1),
        value("1 % low", f.low1Fps >= 0 ? f.low1Fps : o.low1Avg, " FPS", 1, +1),
        value("0.1 % low", f.low01Fps, " FPS", 1, +1),
        value("Frame time, median", f.p50Ms, " ms", 2, -1),
        value("Frame time, 95 %", f.p95Ms, " ms", 2, -1),
        value("Frame time, 99 %", f.p99Ms, " ms", 2, -1),
        value("Frame time, 99.9 %", f.p999Ms, " ms", 2, -1),
        value("Slowest frame", f.worstMs, " ms", 1, -1),
        value("GPU, average", o.gpuAvg, " %", 0, 0),
        value("GPU, peak", o.gpuPeak, " %", 0, 0),
        value("Magpie's GPU, average", o.magpieGpuAvg, " %", 0, 0),
        value("CPU, average", o.cpuAvg, " %", 0, 0),
        value("CPU, peak", o.cpuPeak, " %", 0, 0),
        value("RAM, peak", o.ramPeakMb, " MB", 0, 0),
        value("Video memory, peak", o.vramPeakMb, " MB", 0, 0),
        {"Rendered on", text(s.gpuName)},
        {"Graphics driver", text(s.system.gpuDriver)},
        {"Game window", text(window)},
        {"Monitor", text(monitor.join(", "))},
        {"Graphics setting", text(s.gpuSetting)},
        {"Power", text(power.join(", "))},
        {"Processor", s.system.cpu.isEmpty() ? none
                      : s.system.threads > 0 ? QString("%1 (%2 threads)").arg(s.system.cpu).arg(s.system.threads)
                                             : s.system.cpu},
        value("Memory", s.system.ramMb < 0 ? -1 : s.system.ramMb / 1024, " GB", 1, 0),
        {"System", text(s.system.os)},
        {"App version", text(s.appVersion)},
        {"Warnings", warnings.isEmpty() ? QString("none") : warnings.join("; ")},
    };
}

std::vector<CompareRow> compareSessions(const Session& a, const Session& b)
{
    const std::vector<Row> ra = detailRows(a), rb = detailRows(b);
    std::vector<CompareRow> out;
    for (size_t i = 0; i < ra.size() && i < rb.size(); ++i) {
        CompareRow row{ra[i].label, ra[i].value, rb[i].value, {}, 0};
        if (ra[i].number > 0 && rb[i].number >= 0) {
            const double percent = (rb[i].number / ra[i].number - 1) * 100;
            const int rounded = int(std::lround(percent));
            row.change = rounded == 0 ? QString("same") : QString("%1%2 %").arg(rounded > 0 ? "+" : "").arg(rounded);
            if (rounded != 0)
                row.verdict = ra[i].better * (rounded > 0 ? 1 : -1);
        }
        out.push_back(row);
    }
    return out;
}

QString folderName(const QString& game)
{
    QString out;
    for (const QChar c : game.trimmed()) {
        const bool ok = (c.isLetterOrNumber() && c.unicode() < 128) || c == ' ' || c == '-' || c == '_' || c == '.';
        out += ok ? c : QChar('_');
    }
    while (out.endsWith('.') || out.endsWith(' '))
        out.chop(1);
    out = out.left(60);
    return out.isEmpty() ? QString("game") : out;
}

std::vector<Segment> compareSetups(std::vector<Session> sessions)
{
    std::sort(sessions.begin(), sessions.end(), [](const Session& a, const Session& b) { return a.start < b.start; });
    struct Merge
    {
        Segment seg;
        double w[5] = {0, 0, 0, 0, 0};   // fps, low1, gpu, magpie, cpu
        double sum[5] = {0, 0, 0, 0, 0};
    };
    std::vector<Merge> merged;
    for (const Session& session : sessions) {
        for (const Segment& s : session.segments) {
            auto it = std::find_if(merged.begin(), merged.end(), [&](const Merge& m) { return m.seg.setup == s.setup; });
            if (it == merged.end()) {
                merged.push_back({});
                merged.back().seg.setup = s.setup;
                it = merged.end() - 1;
            }
            Merge& m = *it;
            m.seg.seconds += s.seconds;
            m.seg.percent = s.percent;
            const double values[5] = {s.fpsAvg, s.low1Avg, s.gpuAvg, s.magpieGpuAvg, s.cpuAvg};
            for (int i = 0; i < 5; ++i) {
                if (values[i] >= 0) {
                    m.sum[i] += values[i] * s.seconds;
                    m.w[i] += s.seconds;
                }
            }
            m.seg.gpuPeak = std::max(m.seg.gpuPeak, s.gpuPeak);
            m.seg.cpuPeak = std::max(m.seg.cpuPeak, s.cpuPeak);
            m.seg.ramPeakMb = std::max(m.seg.ramPeakMb, s.ramPeakMb);
            m.seg.vramPeakMb = std::max(m.seg.vramPeakMb, s.vramPeakMb);
        }
    }
    std::vector<Segment> out;
    for (const Merge& m : merged) {
        Segment s = m.seg;
        double* targets[5] = {&s.fpsAvg, &s.low1Avg, &s.gpuAvg, &s.magpieGpuAvg, &s.cpuAvg};
        for (int i = 0; i < 5; ++i)
            *targets[i] = m.w[i] > 0 ? m.sum[i] / m.w[i] : -1;
        out.push_back(s);
    }
    return out;
}

QJsonObject toJson(const Comparison& c)
{
    QJsonObject o;
    o["schemaVersion"] = kSchemaVersion;
    o["time"] = c.time.toString(Qt::ISODate);
    o["game"] = c.game;
    o["setup"] = c.setup;
    o["source"] = QJsonArray{c.sourceW, c.sourceH};
    o["dest"] = QJsonArray{c.destW, c.destH};
    o["sharpnessSource"] = std::round(c.sharpSource * 100) / 100;
    o["sharpnessBilinear"] = std::round(c.sharpBilinear * 100) / 100;
    o["sharpnessScaled"] = std::round(c.sharpScaled * 100) / 100;
    o["gainPercent"] = std::round(c.gainPercent * 10) / 10;
    o["image"] = c.image;
    return o;
}

std::optional<Comparison> comparisonFromJson(const QJsonObject& o)
{
    if (o["schemaVersion"].toInt() < 1 || !o.contains("sharpnessScaled"))
        return std::nullopt;
    Comparison c;
    c.time = QDateTime::fromString(o["time"].toString(), Qt::ISODate);
    c.game = o["game"].toString();
    c.setup = o["setup"].toString();
    c.sourceW = o["source"].toArray().at(0).toInt();
    c.sourceH = o["source"].toArray().at(1).toInt();
    c.destW = o["dest"].toArray().at(0).toInt();
    c.destH = o["dest"].toArray().at(1).toInt();
    c.sharpSource = o["sharpnessSource"].toDouble();
    c.sharpBilinear = o["sharpnessBilinear"].toDouble();
    c.sharpScaled = o["sharpnessScaled"].toDouble();
    c.gainPercent = o["gainPercent"].toDouble();
    c.image = o["image"].toString();
    return c;
}

double sharpness(const std::vector<unsigned char>& gray, int width, int height)
{
    if (width < 3 || height < 3 || gray.size() < size_t(width) * size_t(height))
        return 0;
    double total = 0;
    const auto at = [&](int x, int y) { return double(gray[size_t(y) * width + x]); };
    for (int y = 1; y < height - 1; ++y) {
        for (int x = 1; x < width - 1; ++x) {
            const double gx = at(x + 1, y - 1) + 2 * at(x + 1, y) + at(x + 1, y + 1)
                              - at(x - 1, y - 1) - 2 * at(x - 1, y) - at(x - 1, y + 1);
            const double gy = at(x - 1, y + 1) + 2 * at(x, y + 1) + at(x + 1, y + 1)
                              - at(x - 1, y - 1) - 2 * at(x, y - 1) - at(x + 1, y - 1);
            total += (gx * gx + gy * gy) / 16;   // /16: back to the 0..255 range of one step, squared
        }
    }
    // RMS, not the mean: a blurred edge spreads the same change over more pixels, which keeps the mean
    // gradient but lowers the squared one
    return std::sqrt(total / (double(width - 2) * double(height - 2)));
}

double gainPercent(double scaled, double reference)
{
    return reference > 0 ? (scaled / reference - 1) * 100 : 0;
}

} // namespace Report
