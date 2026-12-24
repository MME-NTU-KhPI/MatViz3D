#include "mainwindowwrapper.h"
#include "mainwindowalgorithmhandler.h"
#include "openglwidgetqml.h"

#include <QDebug>
#include <QSettings>

MainWindowWrapper::MainWindowWrapper(QObject *parent) : QObject(parent)
{
    QSettings settings("MatViz3D", "MatViz3D");
    settings.beginGroup("gif");
    for (const auto& key : settings.childKeys())
        m_gif.setOption(key, settings.value(key).toString());
    connect(Parameters::instance(), &Parameters::algorithmChanged, this, &MainWindowWrapper::gifSettingsChanged);
    connect(&algoManager, &MainWindowAlgorithmHandler::gifSaved, this, [this](double seconds) {
        m_lastGifSeconds = seconds;
        emit gifSettingsChanged();
    });
}

QVariantMap MainWindowWrapper::gifSettings() const
{
    const QString mode = m_gif.mode == gif::Mode::Turntable ? "turntable"
                       : m_gif.mode == gif::Mode::Animation ? "animation" : "generation";
    const QString algorithm = Parameters::instance()->getAlgorithm();
    const bool endpoints = m_gif.mode == gif::Mode::Generation && !algorithm.isEmpty()
                        && !MainWindowAlgorithmHandler::hasGenerationSteps(algorithm);
    const int count = m_gif.playbackCount(endpoints ? 2 : m_gif.frames);
    return {{"mode", mode}, {"size", m_gif.size}, {"frames", m_gif.frames}, {"fps", m_gif.fps},
            {"rotate", m_gif.rotate}, {"loop", m_gif.loop},
            {"endpoints", endpoints}, {"duration", m_gif.duration(count)}, {"lastDuration", m_lastGifSeconds}};
}

bool MainWindowWrapper::validGifSetting(const QString& key, const QString& value) const
{
    auto candidate = m_gif;
    return candidate.setOption(key, value).isEmpty();
}

bool MainWindowWrapper::setGifSetting(const QString& key, const QString& value)
{
    if (!m_gif.setOption(key, value).isEmpty()) return false;
    QSettings settings("MatViz3D", "MatViz3D");
    settings.setValue("gif/" + key, value);
    emit gifSettingsChanged();
    return true;
}

void MainWindowWrapper::onStartButton()
{
    Parameters& params = *Parameters::instance();
    algoManager.runAlgorithm(params.getAlgorithm(), m_gif);
}

void MainWindowWrapper::isometricViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setIsometricView();
    }
}

void MainWindowWrapper::dimetricViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setDimetricView();
    }
}

void MainWindowWrapper::isometricDownViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setIsometricDownView();
    }
}

void MainWindowWrapper::dimetricDownViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setDimetricDownView();
    }
}

void MainWindowWrapper::frontViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setFrontView();
    }
}

void MainWindowWrapper::backViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setBackView();
    }
}

void MainWindowWrapper::topViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setTopView();
    }
}

void MainWindowWrapper::bottomViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setBottomView();
    }
}

void MainWindowWrapper::leftViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setLeftView();
    }
}

void MainWindowWrapper::rightViewButton()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->setRightView();
    }
}

void MainWindowWrapper::zoomToFit()
{
    OpenGLWidgetQML *ogl = OpenGLWidgetQML::getInstance();
    if (ogl)
    {
        ogl->zoomToFit();
    }
}
