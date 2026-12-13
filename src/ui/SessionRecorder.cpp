#include "SessionRecorder.h"

#include "config/AppConfig.h"
#include "core/BuildInfo.h"
#include "core/Logger.h"
#include "display/DisplayBackend.h"
#include "stats/StatsBackend.h"
#include "window/MonitorHelper.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSysInfo>
#include <QThread>

#include <algorithm>

namespace {

const QString kTimes = QString::fromUtf8(" × ");
const QString kDot = QString::fromUtf8(" · ");

void logInfo(const QString &text) { Logger::instance().info(text.toStdString(), "Report"); }

bool writeFile(const QString &path, const QByteArray &data)
{
    QFile f(path);
    return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(data) == data.size();
}

} // namespace

SessionRecorder::SessionRecorder(QObject *parent)
    : QObject(parent)
{
}

SessionRecorder::~SessionRecorder()
{
    finish();
}

QString SessionRecorder::reportsDir()
{
    return QCoreApplication::applicationDirPath() + "/reports";
}

QString SessionRecorder::gameDir(const QString &game)
{
    return reportsDir() + "/" + Report::folderName(game);
}

void SessionRecorder::add(const QString &exePath, const Picture::Facts &facts, const Picture::Result &result,
                          const Stats::GameStats &stats, const QRect &monitor, const QRect &window)
{
    if (!stats.running || exePath.isEmpty()) {
        finish();
        return;
    }
    if (m_csv.isOpen() && QDir::cleanPath(exePath).compare(QDir::cleanPath(m_exe), Qt::CaseInsensitive) != 0)
        finish();   // another game
    if (!m_csv.isOpen())
        begin(exePath, facts, stats);
    if (!m_csv.isOpen() || !facts.windowFound)
        return;   // no game window yet (loading) or any more (closing): nothing to say about the picture

    Report::Sample s;
    s.t = int(m_session.start.secsTo(QDateTime::currentDateTime()));
    if (stats.fps.valid) {
        s.fps = stats.fps.fps;
        s.low1 = stats.fps.low1Fps;
    }
    s.cpu = stats.cpu.value_or(-1);
    s.gpu = stats.gpu.value_or(-1);
    s.magpieGpu = stats.magpieGpu.value_or(-1);
    s.ramMb = stats.ram ? double(*stats.ram) / (1024 * 1024) : -1;
    s.vramMb = stats.vram ? double(*stats.vram) / (1024 * 1024) : -1;
    const Report::SetupState state = result.paused                             ? Report::SetupState::Paused
                                     : result.starting                         ? Report::SetupState::Starting
                                     : result.scaler != Picture::Scaler::None ? Report::SetupState::Scaling
                                                                               : Report::SetupState::Idle;
    s.setup = Report::setupName(result.scalerName, state, result.from.w, result.from.h, result.to.w,
                                result.to.h, facts.window.w, facts.window.h);
    s.percent = result.percent;
    s.onBattery = stats.power.known && stats.power.onBattery;
    m_samples.push_back(s);
    m_csv.write((Report::toCsv(s) + "\n").toUtf8());
    m_csv.flush();
    m_frameMs.insert(m_frameMs.end(), stats.frameMs.begin(), stats.frameMs.end());

    if (m_session.gpuName.isEmpty() && !stats.gpuName.isEmpty()) {
        m_session.gpuName = stats.gpuName;
        for (const Stats::Adapter &a : statsBackend().adapters()) {
            if (a.name == stats.gpuName)
                m_session.system.gpuDriver = a.driverVersion;
        }
    }
    if (m_session.monitor.isEmpty() && facts.monitor.valid())
        m_session.monitor = QString::number(facts.monitor.w) + kTimes + QString::number(facts.monitor.h)
                            + (facts.monitorHz > 0 ? kDot + QString::number(facts.monitorHz) + " Hz" : QString());
    // The monitor under the window's centre, now: the controller's index is from the last scan. A window
    // parked off-screen (the downscaled view) is on none: then the monitor the caller gave.
    int monitorIndex = facts.monitorIndex;
    QRect onMonitor = monitor;
    if (window.isValid()) {
        const QPoint centre = window.center();
        int under = MonitorHelper::getMonitorIndexFromPoint(centre.x(), centre.y());
        if (!MonitorHelper::isPointOnMonitor(centre.x(), centre.y(), under))
            under = 0;   // the helper answers 1 for a point on no monitor
        if (const auto g = under > 0 ? MonitorHelper::getMonitorGeometry(under) : std::nullopt) {
            monitorIndex = under;
            onMonitor = QRect(g->x, g->y, g->w, g->h);
        }
    }
    if (!m_monitorRead && onMonitor.isValid()) {   // once: reading the displays is slow (DDC/CI)
        m_monitorRead = true;
        for (const DisplayModel::Monitor &m : displayBackend().monitors()) {
            if (m.x != onMonitor.x() || m.y != onMonitor.y())
                continue;
            if (m.scaleKnown)
                m_session.monitorScale = m.scale;
            m_session.hdr = !m.hdrSupported ? "not supported" : m.hdrOn ? "on" : "off";
        }
    }
    if (window.isValid()) {
        const bool view = result.scaler == Picture::Scaler::DownscaledView;
        Report::countWindow(m_session.windows,
                            {monitorIndex, window.x(), window.y(), window.width(), window.height(),
                             Report::windowMode(facts.fullScreen, facts.maximized, view, result.percent), 0});
    }
    if (m_session.powerPlan.isEmpty() && stats.power.known) {
        m_session.powerPlan = stats.power.plan;
        m_session.powerMode = stats.power.mode;
    }
    for (const Stats::Warning &w : stats.warnings) {   // one sample a second: a count is the seconds shown
        auto &all = m_session.warnings;
        auto it = std::find_if(all.begin(), all.end(), [&](const Report::Warned &known) { return known.text == w.text; });
        if (it == all.end())
            all.push_back({w.text, 1});
        else
            ++it->seconds;
    }
}

void SessionRecorder::noteAction(const QString &text)
{
    if (!m_csv.isOpen() || text.isEmpty() || int(m_session.actions.size()) >= Report::kMaxActions)
        return;
    const int t = int(m_session.start.secsTo(QDateTime::currentDateTime()));
    if (!m_session.actions.empty() && m_session.actions.back().text == text && t - m_session.actions.back().t < 2)
        return;   // the same line again (a refresh), not a new action
    m_session.actions.push_back({t, text});
}

void SessionRecorder::begin(const QString &exePath, const Picture::Facts &facts, const Stats::GameStats &stats)
{
    Q_UNUSED(facts)
    Q_UNUSED(stats)
    const auto game = AppConfig::instance().gameByPath(exePath);
    m_session = {};
    m_samples.clear();
    m_frameMs.clear();
    m_session.place = AppConfig::instance().reportPlace();
    const Stats::SystemInfo system = statsBackend().systemInfo();
    m_session.system.cpu = system.cpu;
    m_session.system.threads = QThread::idealThreadCount();
    m_session.system.ramMb = system.ramBytes ? double(system.ramBytes) / (1024 * 1024) : -1;
    m_session.system.os = QSysInfo::prettyProductName();
    m_monitorRead = false;
    if (statsBackend().gpuPreferenceSupported())   // what Windows was told for this exe when it started
        m_session.gpuSetting = Stats::gpuPreferenceName(statsBackend().gpuPreference(exePath));
    m_session.game = game && !game->savedName.isEmpty() ? game->savedName : QFileInfo(exePath).completeBaseName();
    m_session.exeName = QFileInfo(exePath).fileName();
    m_session.steamAppId = game ? game->steamAppId : 0;
    m_session.start = QDateTime::currentDateTime();
    m_session.appVersion = BuildInfo::description();
    m_stamp = m_session.start.toString("yyyyMMdd-HHmmss");
    m_session.samplesFile = m_stamp + "-samples.csv";

    const QString dir = gameDir(m_session.game);
    QDir().mkpath(dir);
    m_csv.setFileName(dir + "/" + m_session.samplesFile);
    if (!m_csv.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        Logger::instance().warn("Could not write " + m_csv.fileName().toStdString(), "Report");
        return;
    }
    m_csv.write((Report::samplesHeader() + "\n").toUtf8());
    m_exe = exePath;
}

void SessionRecorder::finish()
{
    if (!m_csv.isOpen())
        return;
    m_csv.close();
    m_session.end = QDateTime::currentDateTime();
    const QString dir = QFileInfo(m_csv.fileName()).absolutePath();
    if (int(m_samples.size()) < Report::kMinSessionSeconds) {
        QFile::remove(m_csv.fileName());
        m_samples.clear();
        m_frameMs.clear();
        return;
    }

    m_session.frames = Report::frameStats(std::move(m_frameMs));
    m_frameMs.clear();
    const Report::Session session = Report::summarize(m_session, m_samples);
    m_samples.clear();
    if (!writeFile(dir + "/" + m_stamp + ".json", QJsonDocument(Report::toJson(session)).toJson())) {
        Logger::instance().warn("Could not write the session summary in " + dir.toStdString(), "Report");
        return;
    }
    QFile all(reportsDir() + "/sessions.csv");
    if (all.open(QIODevice::ReadOnly)) {   // written with other columns (an older version): keep it aside
        const bool sameColumns = QString::fromUtf8(all.readLine()).trimmed() == Report::sessionsHeader();
        all.close();
        if (!sameColumns) {
            QFile::remove(reportsDir() + "/sessions_old.csv");
            all.rename(reportsDir() + "/sessions_old.csv");
            all.setFileName(reportsDir() + "/sessions.csv");
        }
    }
    const bool fresh = !all.exists();
    if (all.open(QIODevice::Append)) {
        if (fresh)
            all.write((Report::sessionsHeader() + "\n").toUtf8());
        all.write((Report::sessionsCsvLine(session) + "\n").toUtf8());
    }
    QStringList setups;
    for (const Report::Segment &s : session.segments)
        setups << QString("%1 (%2 s, FPS %3)").arg(s.setup).arg(s.seconds).arg(s.fpsAvg < 0 ? QString("-") : QString::number(qRound(s.fpsAvg)));
    logInfo(QString("Session saved: %1, %2 s; %3").arg(session.game).arg(session.start.secsTo(session.end)).arg(setups.join("; ")));
    const Report::FrameStats &f = session.frames;
    if (f.frames > 0)
        logInfo(QString("Frames: %1, median %2 ms, 99 % %3 ms, slowest %4 ms, 1 % low %5 FPS, 0.1 % low %6 FPS")
                    .arg(f.frames).arg(f.p50Ms, 0, 'f', 2).arg(f.p99Ms, 0, 'f', 2).arg(f.worstMs, 0, 'f', 1)
                    .arg(f.low1Fps, 0, 'f', 1).arg(f.low01Fps, 0, 'f', 1));
    emit sessionSaved(session.game);
}
