#include "test_ansys_locate.h"
#include "ansyswrapper.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QtTest>

namespace {

void writeExecutable(const QString& path, const QByteArray& content)
{
    QDir().mkpath(QFileInfo(path).path());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(content);
    f.close();
    QVERIFY(f.setPermissions(f.permissions() | QFileDevice::ExeOwner | QFileDevice::ExeUser));
}

} // namespace

// Every test starts with no ANSYS*_DIR at all, whatever the machine has.
void TestAnsysLocate::init()
{
    m_saved.clear();
    const QStringList keys = QProcessEnvironment::systemEnvironment().keys();
    for (const QString& k : keys) {
        if (k.startsWith("ANSYS") && k.endsWith("_DIR")) {
            m_saved.append({ k.toLatin1(), qgetenv(k.toLatin1().constData()) });
            qunsetenv(k.toLatin1().constData());
        }
    }
    qunsetenv("ANSYS252_DIR");
}

void TestAnsysLocate::cleanup()
{
    qunsetenv("ANSYS252_DIR");
    for (const auto& kv : m_saved)
        qputenv(kv.first.constData(), kv.second);
}

void TestAnsysLocate::testNoVariableIsNoAnsys()
{
    QString exe = "x", why;
    int version = 0;
    QVERIFY(!ansysWrapper::locateAnsys(&exe, &version, &why));
    QCOMPARE(version, -1);
    QVERIFY(exe.isEmpty());
    QVERIFY2(why.contains("ANSYS not found"), qPrintable(why));
}

void TestAnsysLocate::testVariableWithoutExecutable()
{
    qputenv("ANSYS252_DIR", "/nonexistent/ansys_inc/v252/ansys");
    QString exe, why;
    int version = 0;
    QVERIFY(!ansysWrapper::locateAnsys(&exe, &version, &why));
    QCOMPARE(version, 252);
    QVERIFY(exe.endsWith("ansys252") || exe.endsWith("ansys252.exe"));
    QVERIFY2(why.contains("executable not found"), qPrintable(why));
}

void TestAnsysLocate::testExecutableFound()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    qputenv("ANSYS252_DIR", root.path().toLocal8Bit());
    QString exe;
    int version = 0;
    QVERIFY(!ansysWrapper::locateAnsys(&exe, &version));   // the folder is there, the program is not
    writeExecutable(exe, "#!/bin/sh\nexit 0\n");
    QString why;
    QVERIFY2(ansysWrapper::locateAnsys(&exe, &version, &why), qPrintable(why));
    QCOMPARE(version, 252);
}

// Without ANSYS the constructor used to call std::terminate() (BUG-005); now
// the wrapper is built, writes its input file, and run() says no.
void TestAnsysLocate::testWrapperWithoutAnsysRefusesToRun()
{
    ansysWrapper wr(true);
    QVERIFY(!wr.run(QStringLiteral("/PREP7\nFINISH\n")));
}

namespace {

// A fake ANSYS installation with `content` as the solver program; the wrapper
// must be built after the variable is set (it looks ANSYS up in its constructor).
bool runFakeAnsys(const QByteArray& content, qint64* ms = nullptr)
{
    QTemporaryDir root;
    if (!root.isValid())
        return false;
    qputenv("ANSYS252_DIR", root.path().toLocal8Bit());
    QString exe;
    ansysWrapper::locateAnsys(&exe);
    writeExecutable(exe, content);
    ansysWrapper wr(true);
    QElapsedTimer t;
    t.start();
    const bool ok = wr.run(QStringLiteral("/PREP7\nFINISH\n"));
    if (ms) *ms = t.elapsed();
    return ok;
}

} // namespace

// The program is there and executable but cannot be started (not a binary,
// no #! line): the wrapper waited for it forever at 100 % CPU (BUG-009).
void TestAnsysLocate::testProgramThatDoesNotStartIsAnError()
{
    qint64 ms = -1;
    QVERIFY(!runFakeAnsys("not a program\n", &ms));
    QVERIFY2(ms < 5000, qPrintable(QString::number(ms)));
}

void TestAnsysLocate::testProgramThatCrashesIsAnError()
{
    QVERIFY(!runFakeAnsys("#!/bin/sh\nkill -9 $$\n"));
}

// 0 and 8 are ANSYS's successful exits; anything else is a failure.
void TestAnsysLocate::testExitCodes()
{
    QVERIFY(runFakeAnsys("#!/bin/sh\nexit 0\n"));
    QVERIFY(runFakeAnsys("#!/bin/sh\nexit 8\n"));
    QVERIFY(!runFakeAnsys("#!/bin/sh\nexit 3\n"));
}

namespace {

class ResultsWrapper : public ansysWrapper
{
public:
    ResultsWrapper() : ansysWrapper(true) {}
    QString resultFile(int n) const { return tempDir.filePath(QString("ls_%1.csv").arg(n)); }
};

} // namespace

// ANSYS ends with 0 (success) but leaves no ls_<n>.csv: reading the results
// indexed an empty table and the program died with SIGSEGV in
// calculateElasticProperties() (BUG-022). Now every step's file is checked.
void TestAnsysLocate::testMissingResultsAreAnError()
{
    QTemporaryDir root;
    QVERIFY(root.isValid());
    qputenv("ANSYS252_DIR", root.path().toLocal8Bit());
    QString exe;
    ansysWrapper::locateAnsys(&exe);
    writeExecutable(exe, "#!/bin/sh\nexit 0\n");   // "succeeds", writes nothing

    ResultsWrapper wr;
    QVERIFY(wr.run(QStringLiteral("/PREP7\nFINISH\n")));
    wr.eps_as_loading = { { 1e-3f, 0, 0, 0, 0, 0 }, { 0, 1e-3f, 0, 0, 0, 0 } };

    QVERIFY(!wr.load_loadstep(1));                   // no file
    QVERIFY(wr.loadstep_results_avg.empty());
    QVERIFY(!wr.calculateElasticProperties().isValid);

    QFile empty(wr.resultFile(1));
    QVERIFY(empty.open(QIODevice::WriteOnly));        // empty file
    empty.close();
    QVERIFY(!wr.load_loadstep(1));
    QVERIFY(!wr.calculateElasticProperties().isValid);

    QFile header(wr.resultFile(1));
    QVERIFY(header.open(QIODevice::WriteOnly | QIODevice::Truncate));   // header, no rows
    header.write("ID;X;Y;Z;UX;UY;UZ;SX;SY;SZ;SXY;SYZ;SXZ;EpsX;EpsY;EpsZ;EpsXY;EpsYZ;EpsXZ\n");
    header.close();
    QVERIFY(!wr.load_loadstep(1));
    QVERIFY(wr.loadstep_results_avg.empty());
    QVERIFY(!wr.calculateElasticProperties().isValid);
}
