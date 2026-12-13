#include "test_numeric_locale.h"
#include "fft_gpu_solver.h"
#include "numericlocale.h"
#include "parent_algorithm.h"
#include "printability.h"
#include "requestcheck.h"

#include <QRegularExpression>
#include <QtTest>
#include <clocale>
#include <cstdio>
#include <map>
#include <string>

namespace {

std::string printed(double x)
{
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", x);
    return text;
}

// A decimal comma between digits: "0,33", "1,000000000e+00f".
bool hasDecimalComma(const std::string& s)
{
    static const QRegularExpression comma(QStringLiteral("\\d,\\d"));
    return comma.match(QString::fromStdString(s)).hasMatch();
}

// The texts that carry numbers out of the program: the request check's
// message, the printability verdict (stored in HDF5) and the OpenCL kernels.
std::string requestCheckText()
{
    std::map<std::string, double> t;
    for (const char* k : { "Ex", "Ey", "Ez" }) t[k] = 653.0;
    t["density"] = 0.30;
    std::string text;
    for (const reqcheck::Issue& i : reqcheck::check(t, reqcheck::Material{ 2.0, 0.38, 1.0 })) text += i.text;
    return text;
}

std::string printabilityVerdict()
{
    const int N = 16;
    int32_t*** v = Parent_Algorithm::Create3D<int32_t>(N, N, N);
    for (int x = 0; x < N; ++x)
        for (int y = 0; y < N; ++y)
            for (int z = 0; z < N; ++z)
                v[x][y][z] = (x == 0) ? 1 : 0;   // one-voxel wall: 0.25 mm, thinner than 0.8 mm
    const std::string verdict = checkPrintability(v, N, PrintabilityThresholds()).verdict;
    Parent_Algorithm::Delete3D<int32_t>(v);
    return verdict;
}

} // namespace

// tests/main.cpp calls useCNumericFormat() right after the application object,
// as main.cpp and solver_compare do; run under LANG=ru_RU.UTF-8 this fails
// without it.
void TestNumericLocale::testProcessKeepsTheDecimalPoint()
{
    QCOMPARE(std::string(std::localeconv()->decimal_point), std::string("."));
    QCOMPARE(printed(0.5), std::string("0.50"));
}

// What Qt does at start-up on a Russian system (setlocale(LC_ALL, "")), then
// what the program does after it: whatever LANG the tests run under.
void TestNumericLocale::testRussianLocaleIsUndone()
{
    const std::string saved = std::setlocale(LC_ALL, nullptr);
    if (!std::setlocale(LC_ALL, "ru_RU.UTF-8") && !std::setlocale(LC_ALL, "ru_RU.utf8"))
        QSKIP("no ru_RU locale on this machine");

    // Without the fix: decimal commas in all three texts.
    QCOMPARE(printed(0.5), std::string("0,50"));
    const bool commaKernel = hasDecimalComma(fftgpu::kernelSource(32));
    const bool commaRequest = hasDecimalComma(requestCheckText());
    const bool commaVerdict = hasDecimalComma(printabilityVerdict());

    useCNumericFormat();
    const std::string kernel = fftgpu::kernelSource(32);
    const std::string request = requestCheckText();
    const std::string verdict = printabilityVerdict();

    std::setlocale(LC_ALL, saved.c_str());
    useCNumericFormat();

    QVERIFY(commaKernel && commaRequest && commaVerdict);   // the check below can see the bug
    QVERIFY2(!hasDecimalComma(kernel), "OpenCL source has a decimal comma");
    QVERIFY2(!hasDecimalComma(request), request.c_str());
    QVERIFY2(request.find("density ≥ 0.33") != std::string::npos, request.c_str());
    QVERIFY2(!hasDecimalComma(verdict), verdict.c_str());
    QVERIFY2(verdict.find("0.80 mm") != std::string::npos, verdict.c_str());
}
