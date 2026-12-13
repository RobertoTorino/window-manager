#include "AppController.h"

#include "config/AppConfig.h"
#include "core/Logger.h"
#include "platform/PlatformBackend.h"

#include <QFileInfo>

namespace {

// Routes the logger to the game's own file (named after its saved name).
void selectLogGame(const QString& exePath)
{
    if (exePath.isEmpty()) {
        Logger::instance().setGame({});
        return;
    }
    QString name = QFileInfo(exePath).completeBaseName();
    if (const auto game = AppConfig::instance().gameByPath(exePath);
        game && !game->savedName.isEmpty())
        name = game->savedName;
    Logger::instance().setGame(name.toStdString());
}

} // namespace

AppController::AppController(QObject *parent)
    : QObject(parent)
    , m_statusText("Select an executable to begin window management.")
{
    m_clock.start();
    AppConfig::instance().load();
    const QString lastExe = AppConfig::instance().currentExePath();
    if (!lastExe.isEmpty()) {
        selectLogGame(lastExe);
        Logger::instance().info(
            "Restoring last executable: " + lastExe.toStdString(),
            "AppController");
        m_windowControl.setTargetExecutable(lastExe);
        m_statusText = "Ready. Loaded last selected executable.";
    } else {
        Logger::instance().info("No previous executable in config", "AppController");
    }
}

QString AppController::statusText() const
{
    return m_statusText;
}

QString AppController::targetExecutable() const
{
    return m_windowControl.targetExecutable();
}

bool AppController::stabilizerEnabled() const
{
    return m_stabilizer.isRunning();
}

quintptr AppController::activeWindow() const
{
    return m_windowControl.activeWindow();
}

AppController::StyleState AppController::queryActiveWindowStyleState() const
{
    StyleState s;
    const quintptr hwnd = m_windowControl.activeWindow();
    if (!hwnd) return s;
    const auto state = platform().windowState(hwnd);
    if (!state.valid) return s;

    s.topmost    = state.topmost;
    s.toolWindow = state.toolWindow;
    s.layered    = state.layered;
    s.noActivate = state.noActivate;
    return s;
}

AppController::VisibilityState AppController::queryActiveWindowVisibilityState() const
{
    VisibilityState v;
    const quintptr hwnd = m_windowControl.activeWindow();
    if (!hwnd) return v;
    const auto state = platform().windowState(hwnd);
    if (!state.valid) return v;

    v.visible    = state.visible;
    v.minimized  = state.minimized;
    v.maximized  = state.maximized;
    v.windowed   = state.hasCaption;
    return v;
}

qint64 AppController::activeWindowPid() const
{
    const quintptr hwnd = m_windowControl.activeWindow();
    for (const auto& w : m_windowControl.scannedWindows()) {
        if (hwnd && w.hwnd == hwnd)
            return w.pid;
    }
    return 0;
}

const std::vector<WindowControl::WindowInfo>& AppController::scannedWindows() const
{
    return m_windowControl.scannedWindows();
}

void AppController::setTargetExecutable(const QString& exePath)
{
    selectLogGame(exePath);
    Logger::instance().info(
        "setTargetExecutable: " + exePath.toStdString(), "AppController");
    if (exePath != m_windowControl.targetExecutable())
        disarmFitCheck();
    m_windowControl.setTargetExecutable(exePath);
    // Auto-scan so the table populates immediately if the game is already running
    const bool found = m_windowControl.scanWindowsForTarget();
    if (found) syncStabilizerTarget();
    publishStatus("Target executable selected");
}

void AppController::scanWindows()
{
    finish(m_windowControl.scanWindowsForTarget(), "Scan complete", "Scan failed");
}

void AppController::refreshWindows()
{
    if (!m_windowControl.refreshWindows())
        return;
    syncStabilizerTarget();
    emit statusChanged();
}

void AppController::applySavedSettings()
{
    finish(m_windowControl.applySavedProfile(), "Applied saved settings", "Apply failed");
}

void AppController::saveCurrentPosition()
{
    finish(m_windowControl.saveCurrentPosition(), "Saved current position", "Save failed");
}

void AppController::moveToMonitor1()
{
    finish(m_windowControl.moveToMonitor(1), "Moved to monitor 1", "Move failed");
}

void AppController::moveToMonitor2()
{
    finish(m_windowControl.moveToMonitor(2), "Moved to monitor 2", "Move failed");
}

void AppController::toggleStabilizer()
{
    if (m_stabilizer.isRunning()) {
        m_stabilizer.stop();
        m_stabilizer.clearTrackedWindow();
        publishStatus("Stabilizer disabled");
        return;
    }

    m_stabilizer.start();
    syncStabilizerTarget();
    publishStatus("Stabilizer enabled");
}

void AppController::nudgeLeft(int step)
{
    finish(m_windowControl.nudge(-step, 0), "Nudged left", "Nudge failed");
}

void AppController::nudgeRight(int step)
{
    finish(m_windowControl.nudge(step, 0), "Nudged right", "Nudge failed");
}

void AppController::nudgeUp(int step)
{
    finish(m_windowControl.nudge(0, -step), "Nudged up", "Nudge failed");
}

void AppController::nudgeDown(int step)
{
    finish(m_windowControl.nudge(0, step), "Nudged down", "Nudge failed");
}

void AppController::growWidth(int step)
{
    finish(m_windowControl.nudge(0, 0, step, 0, true), "Width increased", "Resize failed");
}

void AppController::shrinkWidth(int step)
{
    finish(m_windowControl.nudge(0, 0, -step, 0, true), "Width decreased", "Resize failed");
}

void AppController::growHeight(int step)
{
    finish(m_windowControl.nudge(0, 0, 0, step, true), "Height increased", "Resize failed");
}

void AppController::shrinkHeight(int step)
{
    finish(m_windowControl.nudge(0, 0, 0, -step, true), "Height decreased", "Resize failed");
}

void AppController::setCustomSize(int width, int height)
{
    finish(m_windowControl.setCustomSize(width, height), "Custom size applied", "Set size failed");
}

void AppController::applyHorizontalOverscan(int pixels)
{
    finish(m_windowControl.applyHorizontalOverscan(pixels), "Horizontal overscan applied", "Overscan failed");
}

void AppController::applyVerticalOverscan(int pixels)
{
    finish(m_windowControl.applyVerticalOverscan(pixels), "Vertical overscan applied", "Overscan failed");
}

void AppController::setActiveWindow(quintptr hwnd)
{
    m_windowControl.setActiveWindow(hwnd);
    syncStabilizerTarget();
    publishStatus("Active window changed");
}

void AppController::syncStabilizerTarget()
{
    if (!m_stabilizer.isRunning()) return;
    const quintptr hwnd = m_windowControl.activeWindow();
    int x = 0, y = 0, w = 0, h = 0;
    if (hwnd && m_windowControl.activeWindowRect(x, y, w, h))
        m_stabilizer.trackWindow(hwnd, x, y, w, h);
    else
        m_stabilizer.clearTrackedWindow();
}

void AppController::finish(bool ok, const char* okMsg, const char* failMsg)
{
    if (ok) syncStabilizerTarget();
    publishStatus(ok ? okMsg : failMsg);
}

void AppController::publishStatus(const QString& prefix)
{
    const QString detail = m_windowControl.lastMessage();
    m_statusText = prefix.isEmpty() ? detail : prefix + ": " + detail;

    // Every user action ends up here, so this is what gives each game's log its history.
    const bool failed = m_statusText.contains("fail", Qt::CaseInsensitive);
    auto& log = Logger::instance();
    if (failed)
        log.warn(m_statusText.toStdString(), "Action");
    else
        log.info(m_statusText.toStdString(), "Action");
    emit statusChanged();
}

void AppController::destroyWindow()
{ publishStatus(m_windowControl.destroyWindow() ? "Window closed" : "Close failed"); }

void AppController::hideWindow()
{ publishStatus(m_windowControl.hideWindow() ? "Window hidden" : "Hide failed"); }

void AppController::showWindow()
{ publishStatus(m_windowControl.showWindow() ? "Window shown" : "Show failed"); }

void AppController::minimizeWindow()
{ publishStatus(m_windowControl.minimizeWindow() ? "Window minimized" : "Minimize failed"); }

void AppController::maximizeWindow()
{ publishStatus(m_windowControl.maximizeWindow() ? "Window maximized" : "Maximize failed"); }

void AppController::restoreWindow()
{ publishStatus(m_windowControl.restoreWindow() ? "Window restored" : "Restore failed"); }

void AppController::setWindowed()
{
    finish(m_windowControl.setWindowed(), "Windowed mode set", "Windowed failed");
}

void AppController::setBorderlessFullscreen()
{
    finish(m_windowControl.setBorderlessFullscreen(), "True borderless fullscreen set", "Borderless failed");
}

void AppController::fitToScreen()
{
    finish(m_windowControl.fitToScreen(), "Fit to screen", "Fit failed");
}

void AppController::toggleTopmost()
{ publishStatus(m_windowControl.toggleTopmost() ? "Topmost toggled" : "Toggle failed"); }

void AppController::toggleToolWindow()
{ publishStatus(m_windowControl.toggleToolWindow() ? "Tool window toggled" : "Toggle failed"); }

void AppController::toggleLayered()
{ publishStatus(m_windowControl.toggleLayered() ? "Layered toggled" : "Toggle failed"); }

void AppController::toggleNoActivate()
{ publishStatus(m_windowControl.toggleNoActivate() ? "No-activate toggled" : "Toggle failed"); }

void AppController::resetAll()
{
    finish(m_windowControl.resetAll(), "Window reset to defaults", "Reset failed");
}

bool AppController::launchTarget()
{
    const bool isBatch =
        m_windowControl.targetExecutable().endsWith(".bat", Qt::CaseInsensitive) ||
        m_windowControl.targetExecutable().endsWith(".cmd", Qt::CaseInsensitive);

    if (isBatch)
        m_windowControl.snapshotProcesses();

    const bool ok = m_windowControl.launchTarget();
    publishStatus(ok ? "Launched" : "Launch failed: " + m_windowControl.lastMessage());

    if (ok)
        armFitCheck();

    if (ok && isBatch) {
        m_batchPollCount = 0;
        if (!m_batchPollTimer) {
            m_batchPollTimer = new QTimer(this);
            m_batchPollTimer->setInterval(1000);
            connect(m_batchPollTimer, &QTimer::timeout,
                    this, &AppController::onBatchPollTick);
        }
        m_batchPollTimer->start();
        publishStatus("Batch launched - scanning for game process...");
    }
    return ok;
}

void AppController::onBatchPollTick()
{
    ++m_batchPollCount;
    if (m_batchPollCount > k_batchPollMaxAttempts) {
        m_batchPollTimer->stop();
        Logger::instance().warn(
            "Batch scan timed out after " + std::to_string(k_batchPollMaxAttempts) + " seconds",
            "AppController");
        publishStatus("Batch scan timed out: game process not detected");
        return;
    }

    const bool found = m_windowControl.pollForBatchChild();
    if (found) {
        m_batchPollTimer->stop();
        syncStabilizerTarget();
        publishStatus("Game process detected");
    }
}

void AppController::focusTarget()
{ publishStatus(m_windowControl.focusTarget() ? "Focus restored" : "Focus failed"); }

int AppController::activeWindowMonitorIndex() const
{ return m_windowControl.activeWindowMonitorIndex(); }

void AppController::killTarget()
{
    Logger::instance().info("killTarget requested", "AppController");
    disarmFitCheck();
    m_stabilizer.stop();
    m_stabilizer.clearTrackedWindow();
    publishStatus(m_windowControl.killTarget() ? "Processes killed" : "Kill failed (nothing found)");
}

void AppController::borderlessTM1080p()
{ publishStatus(m_windowControl.setBorderlessSize(1, 1920, 1080) ? "Borderless 1080P (Mon 1)" : m_windowControl.lastMessage()); }

void AppController::borderlessL1080p()
{ publishStatus(m_windowControl.setBorderlessSize(2, 1920, 1080) ? "Borderless 1080P (Mon 2)" : m_windowControl.lastMessage()); }

void AppController::fakeFS1080p()
{ publishStatus(m_windowControl.setFakeFullscreen(1920, 1080) ? "Fake FS 1080P" : m_windowControl.lastMessage()); }

void AppController::fakeFSA1080p()
{ publishStatus(m_windowControl.setFakeFullscreenAspect(1920, 1080) ? "Fake FSA 1080P" : m_windowControl.lastMessage()); }

void AppController::borderlessTM1440p()
{ publishStatus(m_windowControl.setBorderlessSize(1, 2560, 1440) ? "Borderless 1440P (Mon 1)" : m_windowControl.lastMessage()); }

void AppController::borderlessL1440p()
{ publishStatus(m_windowControl.setBorderlessSize(2, 2560, 1440) ? "Borderless 1440P (Mon 2)" : m_windowControl.lastMessage()); }

void AppController::fakeFS1440p()
{ publishStatus(m_windowControl.setFakeFullscreen(2560, 1440) ? "Fake FS 1440P" : m_windowControl.lastMessage()); }

void AppController::fakeFSA1440p()
{ publishStatus(m_windowControl.setFakeFullscreenAspect(2560, 1440) ? "Fake FSA 1440P" : m_windowControl.lastMessage()); }

// ---------------------------------------------------------------------------
// Fit to monitor
// ---------------------------------------------------------------------------

void AppController::setStatus(const QString& text)
{
    m_statusText = text;
    emit statusChanged();
}

void AppController::setFitCheckEnabled(bool enabled)
{
    m_fitCheckEnabled = enabled;
    if (!enabled)
        disarmFitCheck();
}

void AppController::armFitCheck()
{
    if (!m_fitCheckEnabled)
        return;

    if (!m_fitTimer) {
        m_fitTimer = new QTimer(this);
        m_fitTimer->setInterval(500);
        connect(m_fitTimer, &QTimer::timeout, this, &AppController::onFitTick);
    }
    m_fitTrigger.arm(m_clock.elapsed());
    m_fitTimer->start();
    setStatus("Waiting for the game window to settle, then the fit check will open...");
}

void AppController::disarmFitCheck()
{
    m_fitTrigger.disarm();
    if (m_fitTimer)
        m_fitTimer->stop();
}

void AppController::onFitTick()
{
    const auto w = m_windowControl.findPrimaryWindow();
    switch (m_fitTrigger.update(m_clock.elapsed(), w.hwnd, w.ready, w.rect)) {
    case Fit::Trigger::Result::Fire:
        m_fitTimer->stop();
        m_windowControl.scanWindowsForTarget();   // refresh the table
        m_windowControl.setActiveWindow(w.hwnd);  // and act on the window we measured
        syncStabilizerTarget();
        // Nothing to correct with the dialog's default options: don't interrupt the user.
        if (WindowControl::FitMeasurement m;
            m_windowControl.measureFit(WindowControl::FitRequest{}, m) && !m.plan.needsChange()) {
            Logger::instance().info("Fit check: window already fits the monitor, dialog skipped",
                                    "AppController");
            setStatus("Game window already fits the monitor exactly.");
            break;
        }
        Logger::instance().info("Fit check: game window settled, proposing fit", "AppController");
        setStatus("Game window ready: review the proposed fit.");
        emit fitProposed(true);
        break;
    case Fit::Trigger::Result::TimedOut:
        m_fitTimer->stop();
        Logger::instance().warn("Fit check timed out: no game window appeared", "AppController");
        setStatus("Fit check cancelled: no game window appeared in time (use Fit to monitor... later).");
        break;
    case Fit::Trigger::Result::Idle:
        m_fitTimer->stop();
        break;
    case Fit::Trigger::Result::Waiting:
        break;
    }
}

void AppController::requestFitCheck()
{
    if (!m_windowControl.activeWindow() && !m_windowControl.scanWindowsForTarget()) {
        setStatus("Fit check: no game window found. Start the game and press Scan.");
        return;
    }
    emit fitProposed(false);
}

bool AppController::measureFit(const WindowControl::FitRequest& request,
                                         WindowControl::FitMeasurement& out)
{
    return m_windowControl.measureFit(request, out);
}

void AppController::applyFit(const WindowControl::FitRequest& request)
{
    const bool ok = m_windowControl.applyFit(request);
    if (m_windowControl.activeWindow())
        syncStabilizerTarget();
    // lastMessage already says whether the fit is exact, or what is still off
    setStatus(m_windowControl.lastMessage());
    Logger::instance().info(std::string("applyFit ") + (ok ? "exact" : "not exact"), "AppController");
}
