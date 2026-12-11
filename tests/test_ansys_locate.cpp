#include "test_ansys_locate.h"
#include "ansyswrapper.h"

#include <QDir>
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
