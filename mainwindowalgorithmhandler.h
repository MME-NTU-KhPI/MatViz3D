#ifndef MAINWINDOWALGORITHMHANDLER_H
#define MAINWINDOWALGORITHMHANDLER_H

#include "algorithmfactory.h"
#include "growthrecorder.h"
#include "gifencoder.h"
#include <QObject>
#include <ctime>

class MainWindowAlgorithmHandler : public QObject
{
    Q_OBJECT

public:
    explicit MainWindowAlgorithmHandler(QObject *parent = nullptr);

    bool validateParameters();
    static bool hasGenerationSteps(const QString& algorithmName);
    /// False when nothing was generated (invalid parameters, unknown algorithm, no memory,
    /// or the last window was closed during an animation).
    bool runAlgorithm(const QString& algorithmName, gif::Settings options);
    bool saveHeadlessGif(const QString& path, const gif::Settings& options, QString& error);
    void logExecutionTime(clock_t start_time);
    void setAlgorithmFlags(Parent_Algorithm& algorithm, bool animate);
    // Headless solve of the current grid. false (reason logged) when there is
    // nothing to solve, the solver is not available, or the solve or its file failed.
    bool runStressCalculation();

signals:
    void gifSaved(double seconds);
    void algorithmFinished();  // Сигнал для інформування UI

private:
    std::unique_ptr<GrowthRecorder> m_headlessRecording;
    /// Parameters::grain_smooth: cleans the finished structure in place, before anything reads it.
    void cleanGrains(Parent_Algorithm& algorithm, const QString& algorithmName);
    bool executeAlgorithm(Parent_Algorithm& algorithm, const QString& algorithmName, const gif::Settings* recordingOptions);
};

#endif // MAINWINDOWALGORITHMHANDLER_H
