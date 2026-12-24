#ifndef MAINWINDOWWRAPPER_H
#define MAINWINDOWWRAPPER_H

#include <QObject>
#include <QVariantMap>
#include "mainwindowalgorithmhandler.h"

class MainWindowWrapper : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QVariantMap gifSettings READ gifSettings NOTIFY gifSettingsChanged)
public:
    explicit MainWindowWrapper(QObject *parent = nullptr);

    QVariantMap gifSettings() const;
    Q_INVOKABLE bool validGifSetting(const QString& key, const QString& value) const;
    Q_INVOKABLE bool setGifSetting(const QString& key, const QString& value);
    Q_INVOKABLE void onStartButton();
    Q_INVOKABLE void isometricViewButton();
    Q_INVOKABLE void dimetricViewButton();
    Q_INVOKABLE void isometricDownViewButton();
    Q_INVOKABLE void dimetricDownViewButton();
    Q_INVOKABLE void frontViewButton();
    Q_INVOKABLE void backViewButton();
    Q_INVOKABLE void topViewButton();
    Q_INVOKABLE void bottomViewButton();
    Q_INVOKABLE void leftViewButton();
    Q_INVOKABLE void rightViewButton();
    Q_INVOKABLE void zoomToFit();

signals:
    void gifSettingsChanged();

private:
    gif::Settings m_gif;
    double m_lastGifSeconds = 0;
    MainWindowAlgorithmHandler algoManager;
};

#endif // MAINWINDOWWRAPPER_H
