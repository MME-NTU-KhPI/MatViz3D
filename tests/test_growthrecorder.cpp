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
    QTest::addColumn<bool>("demo");
    for (const char* name : {"Voronoi", "Polycrystall", "Probability", "DLCA", "Composite", "Lattice"})
        QTest::newRow(name) << QString::fromLatin1(name) << false;
    for (const char* name : {"Voronoi", "Composite", "Lattice"})
        QTest::newRow(qPrintable(QString(name) + "-demo")) << QString::fromLatin1(name) << true;
}

void TestGrowthRecorder::algorithms()
{
    QFETCH(QString, name);
    QFETCH(bool, demo);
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
            GrowthRecorder log(*grid);
            std::vector<std::vector<int32_t>> states;
            auto snapshot = [&] { states.emplace_back(grid->data(), grid->data() + grid->voxelCount()); };
            snapshot();
            if (!demo && (name == "Composite" || name == "Lattice" || name == "Voronoi")) {
                algo->Generate_To_End();
                snapshot();
                log.capture(*grid, true);
            } else {
                while (!algo->getDone()) {
                    algo->Next_Iteration();
                    snapshot();
                    log.capture(*grid, algo->getDone());
                }
            }
            QCOMPARE(log.stateCount(), states.size());
            for (int limit : {0, 2, 5, 60}) {
                const auto frames = log.selectFrames(limit);
                QCOMPARE(frames.size(), limit ? std::min(states.size(), size_t(limit)) : states.size());
                QCOMPARE(frames.front(), size_t(0));
                QCOMPARE(frames.back(), states.size()-1);
                auto sequential = log.replay(0);
                QVERIFY(sequential);
                for (size_t i = 0; i < frames.size(); ++i) {
                    if (i) {
                        QVERIFY(frames[i] > frames[i-1]);
                        QVERIFY(log.advance(*sequential, frames[i-1], frames[i]));
                    }
                    QCOMPARE(std::memcmp(sequential->data(), states[frames[i]].data(), bytes), 0);
                    const auto frame = log.replay(frames[i]);
                    QVERIFY(frame);
                    QCOMPARE(std::memcmp(frame->data(), states[frames[i]].data(), bytes), 0);
                }
            }
            QCOMPARE(std::memcmp(reference->data(), grid->data(), bytes), 0);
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
    QCOMPARE(log.selectFrames(60), std::vector<size_t>({0}));
    // A large change, a hold, a relabel and a deletion each take one step.
    std::fill_n(grid->data() + 50000, 10000, 9);
    log.capture(*grid, false);
    log.capture(*grid, false);
    grid->data()[0] = 4;
    log.capture(*grid, false);
    grid->data()[0] = 0;
    log.capture(*grid, true);
    QCOMPARE(log.selectFrames(0), std::vector<size_t>({0, 1, 2, 3, 4}));
    QCOMPARE(log.selectFrames(10000), log.selectFrames(0));
    QCOMPARE(log.selectFrames(2), std::vector<size_t>({0, 4}));
    QCOMPARE(log.selectFrames(3), std::vector<size_t>({0, 2, 4}));
    QCOMPARE(log.selectFrames(4), std::vector<size_t>({0, 1, 3, 4}));
    QVERIFY(log.selectFrames(1).empty());
    QCOMPARE(log.replay(0)->data()[50000], 0);
    QCOMPARE(log.replay(1)->data()[59999], 9);
    QCOMPARE(log.replay(2)->data()[0], 7);
    QCOMPARE(log.replay(3)->data()[0], 4);
    QCOMPARE(log.replay(4)->data()[0], 0);
    QVERIFY(!log.replay(5));
}

void TestGrowthRecorder::polycrystallStates()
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
    size_t iteration = 0;
    while (!algo->getDone()) {
        algo->Next_Iteration();
        log.capture(*grid, algo->getDone());
        const auto frame = log.replay(++iteration);
        QVERIFY(frame);
        QCOMPARE(std::memcmp(frame->data(), grid->data(), VoxelGrid::voxelBytes(64)), 0);
    }
    const auto frames = log.selectFrames(60);
    QCOMPARE(frames.size(), size_t(32));
    QCOMPARE(frames, log.selectFrames(0));
    for (size_t i = 0; i < frames.size(); ++i) QCOMPARE(frames[i], i);
    algo->CleanUp();
}

void TestGrowthRecorder::memoryLimit()
{
    auto grid = VoxelGrid::create(8);
    GrowthRecorder log(*grid, 128);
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
    QCOMPARE(log.selectFrames(0), std::vector<size_t>({0, 1, 5}));
    for (size_t i : {2, 3, 4}) QVERIFY(!log.replay(i));
    auto sequential = log.replay(1);
    QVERIFY(sequential);
    QVERIFY(!log.advance(*sequential, 1, 3));
    QVERIFY(log.advance(*sequential, 1, 5));
    QCOMPARE(std::memcmp(grid->data(), sequential->data(), VoxelGrid::voxelBytes(8)), 0);
    auto last = log.replay(5);
    QVERIFY(last);
    QCOMPARE(std::memcmp(grid->data(), last->data(), VoxelGrid::voxelBytes(8)), 0);

    // Skip a burst, then resume at stride 4. Halfway through the timeline
    // is iteration 6, closer to 8 than to the middle retained entry (1).
    std::fill_n(grid->data(), grid->voxelCount(), 0);
    GrowthRecorder sparse(*grid, 256);
    for (int i = 1; i <= 12; ++i) {
        std::fill_n(grid->data(), 100, i >= 2 && i <= 4 ? 1 : 0);
        grid->data()[0] = i;
        sparse.capture(*grid, i == 12);
    }
    QCOMPARE(sparse.selectFrames(0), std::vector<size_t>({0, 1, 8, 12}));
    QCOMPARE(sparse.selectFrames(3), std::vector<size_t>({0, 8, 12}));
    QCOMPARE(sparse.replay(8)->data()[0], 8);
    QVERIFY(sparse.journalBytes() <= 256);

    GrowthRecorder empty(*grid, 0);
    empty.capture(*grid, false);
    empty.capture(*grid, true);
    QCOMPARE(empty.selectFrames(0), std::vector<size_t>({0, 2}));
    QVERIFY(empty.replay(2));
    QCOMPARE(empty.journalBytes(), size_t(0));
}

void TestGrowthRecorder::gifHolds()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("holds.gif");
    gif::Settings options;
    options.frames = 6;
    options.size = 16;
    auto render = [&](int k) {
        QImage image(16, 16, QImage::Format_RGB32);
        image.fill(k < 2 || k == 5 ? Qt::red : Qt::blue);
        if (options.rotate) image.setPixel(k, 0, qRgb(0, 255, 0));
        return image;
    };
    QString error;
    for (bool rotate : {false, true}) {
        options.rotate = rotate;
        QVERIFY2(gif::write(path, options, render, [](int) { return true; }, error), qPrintable(error));
        QImageReader reader(path);
        QCOMPARE(reader.imageCount(), rotate ? 6 : 3);
        int elapsed = 0;
        for (int k = 0; k < reader.imageCount(); ++k) {
            QVERIFY(!reader.read().isNull());
            elapsed += reader.nextImageDelay();
            if (!rotate) QCOMPARE(reader.nextImageDelay(), QList<int>({130, 200, 70})[k]);
        }
        QCOMPARE(elapsed, 400);
    }
    options.fps = 1;
    auto still = [&](int) { return render(0); };
    for (int count : {1, 656}) {
        options.frames = count;
        QVERIFY2(gif::write(path, options, still, [](int) { return true; }, error), qPrintable(error));
        QImageReader reader(path);
        QCOMPARE(reader.imageCount(), count == 1 ? 1 : 2);
        int elapsed = 0;
        while (reader.canRead()) {
            QVERIFY(!reader.read().isNull());
            elapsed += reader.nextImageDelay();
        }
        QCOMPARE(elapsed, count * 1000);
    }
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
