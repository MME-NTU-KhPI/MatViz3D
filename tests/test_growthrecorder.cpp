#include "test_growthrecorder.h"
#include "algorithmfactory.h"
#include "growthrecorder.h"
#include "gifencoder.h"
#include <QImageReader>
#include <QRandomGenerator>
#include "hdf5wrapper.h"
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <cstring>

void TestGrowthRecorder::algorithms_data()
{
    QTest::addColumn<QString>("name");
    for (const char* name : {"Voronoi", "Polycrystall", "Probability", "DLCA", "Composite", "Lattice"})
        QTest::newRow(name) << QString::fromLatin1(name);
}

void TestGrowthRecorder::algorithms()
{
    QFETCH(QString, name);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    std::shared_ptr<VoxelGrid> reference;
    const QString off = dir.filePath("off.h5"), on = dir.filePath("on.h5");
    for (bool record : {false, true}) {
        Parameters::resetDefaults();
        auto& params = *Parameters::instance();
        params.setWorkingDirectory(dir.path());
        params.setAlgorithm(name);
        params.setSize(16);
        params.setPoints(30);
        params.setSeed(42);
        auto algo = AlgorithmFactory::instance().createAlgorithm(name, params);
        QVERIFY(algo);
        QVERIFY(algo->Allocate_Memory());
        algo->Initialization(false);
        auto grid = algo->grid();
        const size_t bytes = VoxelGrid::voxelBytes(grid->size());
        if (!record) {
            algo->Generate_To_End();
            reference = grid;
        } else {
            GrowthRecorder log(*grid, name);
            auto first = log.replay(0);
            QVERIFY(first);
            while (!algo->getDone()) {
                algo->Next_Iteration();
                log.capture(*grid, algo->getDone());
            }
            const auto frames = log.selectFrames(60);
            QCOMPARE(frames.size(), size_t(60));
            auto key = log.replay(frames.front());
            auto last = log.replay(frames.back());
            QVERIFY(key && last);
            QCOMPARE(std::memcmp(first->data(), key->data(), bytes), 0);
            QCOMPARE(std::memcmp(last->data(), grid->data(), bytes), 0);
            QCOMPARE(std::memcmp(reference->data(), grid->data(), bytes), 0);
            QCOMPARE(log.isTurntable(), name == "Composite" || name == "Lattice");
        }
        HDF5Wrapper file((record ? on : off).toStdString());
        file.write("/1", "voxels", grid->rows(), grid->size());
        algo->CleanUp();
    }
    const auto diff = QStandardPaths::findExecutable("h5diff");
    if (!diff.isEmpty())
        QCOMPARE(QProcess::execute(diff, {off, on, "/1/voxels"}), 0);
}

void TestGrowthRecorder::frameSelection()
{
    auto grid = VoxelGrid::create(40);
    grid->at(0, 0, 0) = 7;
    GrowthRecorder log(*grid);
    // 1, 2, 8, 10 cumulative changes. The midpoint is nearest step 3
    // on a tie, and the same voxel can change twice or return to void.
    for (int i = 1; i <= 4; ++i) {
        grid->at(0, 0, 0) = i == 4 ? 0 : i;
        if (i == 3) std::fill_n(grid->data() + 50000, 5, 9);
        if (i == 4) grid->data()[50000] = 0;
        log.capture(*grid, i == 4);
        QCOMPARE(log.isTurntable(), i <= 2);
    }
    QCOMPARE(log.selectFrames(5), std::vector<size_t>({0, 2, 3, 3, 4}));
    QCOMPARE(log.replay(3)->data()[50000], 9);
    QCOMPARE(log.replay(4)->data()[50000], 0);
    QCOMPARE(log.replay(0)->data()[0], 7);
    QVERIFY(!log.replay(5));
    QVERIFY(log.selectFrames(0).empty());
    QCOMPARE(log.selectFrames(1).front(), size_t(4));

    GrowthRecorder unchanged(*grid);
    unchanged.capture(*grid, true);
    QCOMPARE(unchanged.selectFrames(3), std::vector<size_t>({0, 0, 0}));
    QVERIFY(unchanged.isTurntable());
}

void TestGrowthRecorder::memoryLimit()
{
    auto grid = VoxelGrid::create(8);
    GrowthRecorder log(*grid, {}, 128);
    grid->data()[0] = 1;
    log.capture(*grid, false);
    std::fill_n(grid->data(), 100, 2);
    log.capture(*grid, false);
    QCOMPARE(log.stride(), size_t(2));
    log.capture(*grid, false);
    QCOMPARE(log.stride(), size_t(2));
    log.capture(*grid, false);
    QCOMPARE(log.stride(), size_t(4));
    grid->data()[511] = 42;
    log.capture(*grid, true); // off the sampling interval and too large for the journal
    QVERIFY(log.journalBytes() <= 128);
    QCOMPARE(log.replay(1)->data()[0], 1);
    auto last = log.replay(log.selectFrames(60).back());
    QVERIFY(last);
    QCOMPARE(std::memcmp(grid->data(), last->data(), VoxelGrid::voxelBytes(8)), 0);
}

void TestGrowthRecorder::gifRoundTrip()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("growth.gif");
    gif::Settings options;
    options.frames = 6;
    options.size = 160;
    auto render = [&](int k) {
        QImage image(options.size, options.size, QImage::Format_RGB32);
        QRandomGenerator rng(42 + k);
        // High entropy to exercise every LZW code width and dictionary clears.
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                const int v = rng.bounded(256);
                image.setPixel(x, y, qRgb((v & 7)*32, ((v >> 3) & 7)*32, (v >> 6)*64));
            }
        return image;
    };
    QString error;
    QByteArray first;
    for (int i = 0; i < 2; ++i) {
        QVERIFY2(gif::write(path, options, render, [](int) { return true; }, error), qPrintable(error));
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto data = file.readAll();
        QVERIFY(data.startsWith("GIF89a"));
        if (!i) first = data;
        else QCOMPARE(data, first);
    }
    QImageReader reader(path);
    QCOMPARE(reader.size(), QSize(options.size, options.size));
    QCOMPARE(reader.imageCount(), options.frames);
    QCOMPARE(reader.loopCount(), -1);
    int ms = 0;
    for (int k = 0; k < options.frames; ++k) {
        QCOMPARE(reader.read().convertToFormat(QImage::Format_RGB32), render(k));
        ms += reader.nextImageDelay();
    }
    QCOMPARE(ms, 400);
}

void TestGrowthRecorder::gifCancellation()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("growth.gif");
    gif::Settings options;
    options.size = 32;
    options.frames = 4;
    auto render = [](int) {
        QImage image(32, 32, QImage::Format_RGB32);
        image.fill(Qt::red);
        return image;
    };
    QString error;
    QVERIFY(!gif::write(path, options, render, [](int k) { return k < 2; }, error));
    QVERIFY(error.isEmpty());
    QVERIFY(!QFile::exists(path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("original");
    file.close();
    QVERIFY(!gif::write(path, options, render, [](int k) { return k < 4; }, error));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QCOMPARE(file.readAll(), QByteArray("original"));
}
