#pragma once

#include <QDateTime>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

/**
 * Pure logic behind the game session reports (Reports tab): no OS calls, no widgets (tst_report).
 *
 * While a game runs the app keeps one sample a second in reports/<game>/<start>-samples.csv; when the
 * game ends, the session's summary goes to reports/<game>/<start>.json and a row to reports/sessions.csv.
 * The summary has one Segment per *setup* (what showed the picture and at what sizes, e.g.
 * "Magpie FSR 1600 × 900 → 1920 × 1080"), so the same game can be compared across setups. A picture
 * comparison (Magpie against a plain stretch of the same frame) is kept as compare-<time>.json + .png.
 *
 * No private data: the game's name and exe file name only, no user names, paths, PC name or serials.
 * "Where it was played" is a label the user types (Session::place).
 */
namespace Report {

constexpr int kSchemaVersion = 2;   // 2: frame times, system, place, warnings with seconds, actions
constexpr int kMinSessionSeconds = 10;   // shorter sessions are not kept

// One second of a session. -1: not known.
struct Sample
{
    int     t{0};             // seconds since the session started
    double  fps{-1};
    double  low1{-1};         // 1 % low
    double  cpu{-1};
    double  gpu{-1};          // the game's busiest GPU engine
    double  magpieGpu{-1};    // Magpie's own GPU use
    double  ramMb{-1};
    double  vramMb{-1};
    QString setup;            // see setupName
    int     percent{100};     // the scale of that setup
    bool    onBattery{false};
};

QString samplesHeader();
QString toCsv(const Sample& s);
std::optional<Sample> sampleFromCsv(const QString& line);
std::vector<Sample> readSamples(const QString& csvText);   // skips the header and broken lines

// What the scaler did at that second.
enum class SetupState { Scaling, Paused, Starting, Idle };   // Idle: not scaling, or no scaler at all

// "Magpie FSR 1600 × 900 → 1920 × 1080", "Downscaled view 3840 × 2160 → 1920 × 1080", "Magpie FSR paused",
// "Magpie FSR starting", "Magpie FSR not scaling 1920 × 1080", "No scaler 1920 × 1080".
// scaler: Picture's scalerName; from/to: what it scales (Scaling); window: the game's drawn area (Idle).
QString setupName(const QString& scaler, SetupState state, int fromW, int fromH, int toW, int toH, int windowW,
                  int windowH);

// The figures for one setup (or the whole session). -1: no value seen.
struct Segment
{
    QString setup;
    int     seconds{0};
    int     percent{100};
    double  fpsAvg{-1};
    double  low1Avg{-1};
    double  gpuAvg{-1};
    double  gpuPeak{-1};
    double  magpieGpuAvg{-1};
    double  cpuAvg{-1};
    double  cpuPeak{-1};
    double  ramPeakMb{-1};
    double  vramPeakMb{-1};
};

// One Segment per setup, in the order each first appears; overall: every sample.
std::vector<Segment> segmentsOf(const std::vector<Sample>& samples);
Segment overallOf(const std::vector<Sample>& samples);

// Frame times of a session (or any list of them), ms. -1 / 0 frames: nothing measured.
struct FrameStats
{
    qint64 frames{0};
    double avgMs{-1};
    double p50Ms{-1};      // median
    double p95Ms{-1};
    double p99Ms{-1};
    double p999Ms{-1};
    double worstMs{-1};
    double low1Fps{-1};    // the frame rate of the slowest 1 % of the frames
    double low01Fps{-1};   // ... of the slowest 0.1 %
};
FrameStats frameStats(std::vector<float> frameMs);

// The machine, without anything that names it or its user.
struct System
{
    QString cpu;           // "Intel(R) Core(TM) i5-10300H CPU @ 2.50GHz"
    int     threads{0};
    double  ramMb{-1};
    QString os;            // "Windows 11 Version 25H2"
    QString gpuDriver;     // of the card the game rendered on
};

struct Warned
{
    QString text;
    int     seconds{0};    // how long it was shown
    bool operator==(const Warned&) const = default;
};

struct Action
{
    int     t{0};          // seconds since the session started
    QString text;          // the status line of what the user did in the app
    bool operator==(const Action&) const = default;
};
constexpr int kMaxActions = 300;

// The game's window as it was for a while: where, how big, in what mode.
struct GameWindow
{
    int     monitor{0};    // 1-based; 0: not known
    int     x{0};          // the whole window on the desktop, physical pixels
    int     y{0};
    int     w{0};
    int     h{0};
    QString mode;          // see windowMode
    int     seconds{0};    // how long it stayed like this
    bool sameAs(const GameWindow& o) const
    {
        return monitor == o.monitor && x == o.x && y == o.y && w == o.w && h == o.h && mode == o.mode;
    }
    bool operator==(const GameWindow&) const = default;
};
constexpr int kMaxWindows = 40;

// "Borderless full screen", "Maximized", "Windowed"; behind the downscaled view (the window is parked
// off-screen meanwhile): "Downscaled view 50 %" with the view's scale.
QString windowMode(bool fullScreen, bool maximized, bool downscaledView, int viewPercent);
// One more second of the window as it is now: counted with the same state seen before, else added
// (first seen first; after kMaxWindows states new ones are dropped).
void countWindow(std::vector<GameWindow>& windows, GameWindow now);
// "1920 × 1080 at 0, -1080 on monitor 2, borderless full screen"
QString windowText(const GameWindow& w);

struct Session
{
    QString   game;           // the saved name
    QString   exeName;        // file name only
    quint32   steamAppId{0};
    QDateTime start;
    QDateTime end;
    QString   appVersion;
    QString   gpuName;
    QString   monitor;        // "1920 × 1080 · 120 Hz"
    int       monitorScale{0};    // Windows' scale of that monitor, percent; 0: not known
    QString   hdr;                // "on", "off", "not supported"; empty: not known
    QString   gpuSetting;         // Windows' graphics setting for the game: "High performance"; empty: not known
    QString   powerPlan;          // "Balanced"; empty: not known
    QString   powerMode;          // Windows 11's power mode: "Best performance"; empty: not known
    int       batterySeconds{0};  // of the recorded seconds, how many on battery (summarize)
    QString   samplesFile;    // file name next to the JSON
    QString   place;          // where it was played: a label the user chose ("Laptop, on the TV")
    System    system;
    FrameStats frames;
    std::vector<Warned> warnings;
    std::vector<Action> actions;
    std::vector<GameWindow> windows;   // the game's window, each state it was in
    std::vector<Segment> segments;
    Segment   overall;
};

// "45 s", "2 min 5 s", "1 h 2 min"
QString duration(qint64 seconds);

// A session as label / value lines (Reports tab, Details), always the same lines in the same order
// ("-" where nothing is known). number: the value behind it, -1 if there is none to compare;
// better: +1 higher is better, -1 lower is better, 0 neither.
struct Row
{
    QString label;
    QString value;
    double  number{-1};
    int     better{0};
};
std::vector<Row> detailRows(const Session& s);

// Two sessions line by line. change: "+12 %" of b against a where both have a number; verdict: +1 b is
// better, -1 b is worse, 0 the same (under 1 %) or not a matter of better.
struct CompareRow
{
    QString label;
    QString a;
    QString b;
    QString change;
    int     verdict{0};
};
std::vector<CompareRow> compareSessions(const Session& a, const Session& b);

Session summarize(Session meta, const std::vector<Sample>& samples);   // fills segments and overall

QJsonObject toJson(const Session& s);
std::optional<Session> sessionFromJson(const QJsonObject& o);

// reports/sessions.csv: one row per session, all games.
QString sessionsHeader();
QString sessionsCsvLine(const Session& s);

// A file-system-safe folder name for a game: letters, digits, space, '-', '_', '.'; others become '_'.
QString folderName(const QString& game);

// A game's setups over all its sessions, each merged (averages weighted by seconds), in the order each
// was first seen: the comparison chart.
std::vector<Segment> compareSetups(std::vector<Session> sessions);

// A picture comparison: the same moment as the game drew it, stretched plainly (bilinear) and as the scaler
// showed it. Sharpness: see sharpness(); gain: scaled against bilinear, percent.
struct Comparison
{
    QDateTime time;
    QString   game;
    QString   setup;
    int       sourceW{0};
    int       sourceH{0};
    int       destW{0};
    int       destH{0};
    double    sharpSource{0};     // the game's own frame, 1:1
    double    sharpBilinear{0};
    double    sharpScaled{0};
    double    gainPercent{0};
    QString   image;              // the side-by-side PNG, file name next to the JSON
};
QJsonObject toJson(const Comparison& c);
std::optional<Comparison> comparisonFromJson(const QJsonObject& o);

// RMS gradient of the luminance (Sobel, "Tenengrad"), 0..~255: higher = sharper. Blur lowers it even where
// the mean gradient stays the same. `gray` is width*height
// bytes, row by row.
double sharpness(const std::vector<unsigned char>& gray, int width, int height);
double gainPercent(double scaled, double reference);   // (scaled / reference - 1) * 100; 0 without a reference

} // namespace Report
