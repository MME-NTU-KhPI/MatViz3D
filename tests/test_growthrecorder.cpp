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
    // 1, 2, 8, 10 cumulative changes. A voxel may be relabelled or cleared.
    // The third step contains two intermediate presentation frames.
    for (int i = 1; i <= 4; ++i) {
        grid->at(0, 0, 0) = i == 4 ? 0 : i;
        if (i == 3) std::fill_n(grid->data() + 50000, 5, 9);
        if (i == 4) grid->data()[50000] = 0;
        log.capture(*grid, i == 4);
        QCOMPARE(log.isTurntable(), i <= 2);
    }
    QCOMPARE(log.selectFrames(5), std::vector<size_t>({0, 3, 5, 8, 10}));
    QCOMPARE(log.replay(8)->data()[50000], 9);
    QCOMPARE(log.replay(10)->data()[50000], 0);
    QCOMPARE(log.replay(0)->data()[0], 7);
    QVERIFY(!log.replay(11));
    QVERIFY(log.selectFrames(0).empty());
    QCOMPARE(log.selectFrames(1).front(), size_t(10));

    GrowthRecorder unchanged(*grid);
    unchanged.capture(*grid, true);
    QCOMPARE(unchanged.selectFrames(3), std::vector<size_t>({0, 0, 0}));
    QVERIFY(unchanged.isTurntable());
}

void TestGrowthRecorder::connectedFronts()
{
    auto grid = VoxelGrid::create(12);
    // Two disjoint planes advance towards smaller x (opposite scan order).
    for (int y = 0; y < 8; ++y) {
        grid->at(9, y, 0) = 1;
        grid->at(9, y, 9) = 2;
    }
    GrowthRecorder log(*grid);
    for (int x = 6; x <= 8; ++x)
        for (int y = 0; y < 8; ++y) {
            grid->at(x, y, 0) = 1;
            grid->at(x, y, 9) = 2;
        }
    log.capture(*grid, true);

    // Every prefix must extend the previous one. Within a layer each
    // connected strip receives half the growth, to within one voxel.
    auto previous = log.replay(0);
    for (size_t k = 1; k <= 48; ++k) {
        auto frame = log.replay(k);
        QVERIFY(frame);
        int a = 0, b = 0;
        for (int x = 6; x <= 8; ++x) {
            for (int z : {0, 9}) {
                int runs = 0;
                for (int y = 0; y < 8; ++y) {
                    const int id = frame->at(x, y, z);
                    QVERIFY(id >= previous->at(x, y, z));
                    if (!id) continue;
                    QCOMPARE(id, z == 0 ? 1 : 2);
                    QCOMPARE(frame->at(x+1, y, z), id);
                    if (y == 0 || !frame->at(x, y-1, z)) ++runs;
                    if (z == 0) ++a;
                    else ++b;
                }
                QVERIFY(runs <= 1);
            }
        }
        QCOMPARE(size_t(a + b), k);
        QVERIFY(std::abs(a - b) <= 1);
        previous = frame;
    }
}

void TestGrowthRecorder::periodicAndDetachedFronts()
{
    auto grid = VoxelGrid::create(8);
    grid->at(0, 3, 3) = 7;
    GrowthRecorder log(*grid);
    for (int x = 4; x < 8; ++x) grid->at(x, 3, 3) = 7;
    grid->at(1, 1, 1) = grid->at(1, 1, 2) = 9;
    log.capture(*grid, true);
    for (int k = 1; k <= 4; ++k) {
        auto frame = log.replay(k, true);
        QVERIFY(frame);
        for (int x = 4; x < 8; ++x) QCOMPARE(frame->at(x, 3, 3), x >= 8-k ? 7 : 0);
        QCOMPARE(frame->at(1, 1, 1), 0);
    }
    const auto detached = log.replay(5, true);
    QCOMPARE(detached->at(1, 1, 1) + detached->at(1, 1, 2), 9);
    QCOMPARE(log.replay(6, true)->at(1, 1, 2), 9);

    // Replacing a band must advance from its new owner's side, not
    // from the lower index or from an unrelated adjacent grain.
    for (int x = 1; x < 4; ++x) grid->at(x, 3, 3) = 4;
    grid->at(0, 3, 3) = 3;
    GrowthRecorder replacement(*grid);
    for (int x = 1; x < 4; ++x) grid->at(x, 3, 3) = 7;
    replacement.capture(*grid, true);
    auto midway = replacement.replay(2);
    QCOMPARE(midway->at(1, 3, 3), 4);
    QCOMPARE(midway->at(2, 3, 3), 7);
    QCOMPARE(midway->at(3, 3, 3), 7);
}

void TestGrowthRecorder::uniformPolycrystall()
{
    Parameters::resetDefaults();
    auto& params = *Parameters::instance();
    params.setAlgorithm("Polycrystall");
    params.setSize(64);
    params.setPoints(30);
    params.setSeed(42);
    auto algo = AlgorithmFactory::instance().createAlgorithm("Polycrystall", params);
    QVERIFY(algo && algo->Allocate_Memory());
    algo->Initialization(false);
    const auto grid = algo->grid();
    GrowthRecorder log(*grid);
    while (!algo->getDone()) {
        algo->Next_Iteration();
        log.capture(*grid, algo->getDone());
    }
    const auto frames = log.selectFrames(60);
    QCOMPARE(frames.size(), size_t(60));
    auto previous = log.replay(frames.front());
    QVERIFY(previous);
    for (size_t k = 1; k < frames.size(); ++k) {
        auto current = log.replay(frames[k]);
        QVERIFY(current);
        size_t changed = 0;
        for (size_t i = 0; i < grid->voxelCount(); ++i) {
            if (previous->data()[i] == current->data()[i]) continue;
            QCOMPARE(previous->data()[i], 0);
            QCOMPARE(current->data()[i], grid->data()[i]);
            ++changed;
        }
        // 64^3 minus 30 nuclei over 59 transitions. No held frame or jump.
        QVERIFY(changed == 4442 || changed == 4443);
        previous = current;
    }
    QCOMPARE(std::memcmp(previous->data(), grid->data(), VoxelGrid::voxelBytes(64)), 0);
    algo->CleanUp();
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
    auto middle = log.replay(51);
    QVERIFY(middle);
    QCOMPARE(std::count(middle->data(), middle->data() + grid->voxelCount(), 2), 50);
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

void TestGrowthRecorder::gifFrameTiming()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("timing.gif");
    gif::Settings options;
    options.frames = 61;
    options.size = 16;
    auto render = [](int k) {
        QImage image(16, 16, QImage::Format_RGB32);
        image.fill(qRgb(k, 0, 0));
        return image;
    };
    for (int fps : {1, 15, 24, 25, 30, 50, 60, 100}) {
        options.fps = fps;
        QString error;
        QVERIFY2(gif::write(path, options, render, [](int) { return true; }, error), qPrintable(error));
        // Inspect the encoded centiseconds directly. Some readers lengthen
        // a 10 ms delay before exposing it to the caller.
        QFile file(path);
        QVERIFY(file.open(QIODevice::ReadOnly));
        const auto data = file.readAll();
        const QByteArray control("\x21\xf9\x04", 3);
        qsizetype pos = 0;
        int elapsed = 0;
        for (int k = 1; k <= options.frames; ++k) {
            pos = data.indexOf(control, pos);
            QVERIFY(pos >= 0 && pos + 8 <= data.size());
            const int delay = uchar(data[pos+4]) + 256 * uchar(data[pos+5]);
            QVERIFY(delay == 100 / fps || delay == (100 + fps - 1) / fps);
            elapsed += delay;
            QVERIFY(2 * std::abs(elapsed * fps - k * 100) <= fps);
            pos += 8;
        }
        QCOMPARE(elapsed, (options.frames * 100 + fps / 2) / fps);
    }
}

void TestGrowthRecorder::gifPalette()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("colours.gif");
    gif::Settings options;
    options.frames = 2;
    options.size = 64;
    auto render = [](int k) {
        QImage image(64, 64, QImage::Format_RGB32);
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                // Two adjacent shades in a single RGB555 bin, then a
                // shaded two-grain interface with over 256 distinct colours.
                image.setPixel(x, y, k == 0 ? (x < 32 ? qRgb(80, 80, 80) : qRgb(87, 87, 87))
                                            : qRgb(x < 32 ? 80 : 160, 96 + y, 128 + x % 8));
            }
        return image;
    };
    QString error;
    QVERIFY2(gif::write(path, options, render, [](int) { return true; }, error), qPrintable(error));
    QImageReader reader(path);
    QCOMPARE(reader.read().convertToFormat(QImage::Format_RGB32), render(0));
    const auto decoded = reader.read();
    QVERIFY(!decoded.isNull());
    const auto original = render(1);
    for (int y = 0; y < 64; ++y) {
        QVERIFY(qRed(decoded.pixel(32, y)) - qRed(decoded.pixel(31, y)) >= 75);
        for (int x = 0; x < 64; ++x) {
            const QRgb a = original.pixel(x, y), b = decoded.pixel(x, y);
            QVERIFY(std::abs(qGreen(a) - qGreen(b)) <= 3);
            QVERIFY(std::abs(qBlue(a) - qBlue(b)) <= 3);
        }
    }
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
