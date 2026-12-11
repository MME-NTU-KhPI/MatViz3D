#ifndef MAINWINDOWALGORITHMHANDLER_H
#define MAINWINDOWALGORITHMHANDLER_H

#include "algorithmfactory.h"
#include <QObject>
#include <ctime>

class MainWindowAlgorithmHandler : public QObject
{
    Q_OBJECT

public:
    explicit MainWindowAlgorithmHandler(QObject *parent = nullptr);

    bool validateParameters();
    /// False when nothing was generated (invalid parameters, unknown algorithm, no memory).
    bool runAlgorithm(const QString& algorithmName);
    void logExecutionTime(clock_t start_time);
    void setAlgorithmFlags(Parent_Algorithm& algorithm);
    void runStressCalculation();

signals:
    void algorithmFinished();  // Сигнал для інформування UI

private:
    void startGifRecording();
    void stopGifRecording();
    bool executeAlgorithm(Parent_Algorithm& algorithm, const QString& algorithmName);
};

#endif // MAINWINDOWALGORITHMHANDLER_H
