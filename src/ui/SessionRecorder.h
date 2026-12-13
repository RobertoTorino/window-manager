#pragma once

#include "stats/PictureInfo.h"
#include "stats/SessionReport.h"
#include "stats/StatsModel.h"

#include <QFile>
#include <QObject>
#include <QRect>

#include <vector>

/**
 * Records a game session for the Reports tab: one Report::Sample a second into
 * reports/<game>/<start>-samples.csv while the game runs (written as it goes, so a crash keeps it), and
 * when the game ends (or the app closes) the summary into <start>.json and a row into reports/sessions.csv.
 * Sessions shorter than Report::kMinSessionSeconds are dropped. The summary also has the frame times of the
 * whole session (percentiles, 0.1 % low), the machine, how long each warning was shown and what the user did
 * in the app (noteAction).
 */
class SessionRecorder : public QObject
{
    Q_OBJECT

public:
    explicit SessionRecorder(QObject *parent = nullptr);
    ~SessionRecorder() override;

    static QString reportsDir();   // <app folder>/reports
    static QString gameDir(const QString &game);

    // Each second (MainWindow::updatePicture): starts, continues or ends the session.
    // monitor: the game's monitor on the desktop (physical pixels; empty: not known), to find its scale and HDR.
    // window: the game's whole window on the desktop (empty: not known).
    void add(const QString &exePath, const Picture::Facts &facts, const Picture::Result &result,
             const Stats::GameStats &stats, const QRect &monitor = {}, const QRect &window = {});
    void finish();   // the game ended or the app closes

    // Something the user did in the app (the controller's status line); kept while a session runs.
    void noteAction(const QString &text);

signals:
    void sessionSaved(const QString &game);

private:
    void begin(const QString &exePath, const Picture::Facts &facts, const Stats::GameStats &stats);

    QFile   m_csv;
    QString m_exe;
    QString m_stamp;
    Report::Session m_session;          // the metadata so far
    std::vector<Report::Sample> m_samples;
    std::vector<float> m_frameMs;        // every frame time of the session
    bool    m_monitorRead{false};        // the monitor's scale and HDR were looked up
};
