#ifndef TEST_ANSYS_LOCATE_H
#define TEST_ANSYS_LOCATE_H

#include <QByteArray>
#include <QList>
#include <QObject>
#include <QPair>

// Finding and starting ANSYS (ansysWrapper) on a machine set up by the test.
class TestAnsysLocate : public QObject
{
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void testNoVariableIsNoAnsys();
    void testVariableWithoutExecutable();
    void testExecutableFound();
    void testWrapperWithoutAnsysRefusesToRun();
    void testProgramThatDoesNotStartIsAnError();
    void testProgramThatCrashesIsAnError();
    void testExitCodes();
    void testMissingResultsAreAnError();

private:
    QList<QPair<QByteArray, QByteArray>> m_saved;   // ANSYS*_DIR of the environment the tests ran in
};

#endif // TEST_ANSYS_LOCATE_H
