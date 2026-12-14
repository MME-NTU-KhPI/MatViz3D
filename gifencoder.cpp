#include "gifencoder.h"
#include <QEventLoop>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QtConcurrentRun>
#include <algorithm>
#include <array>
#include <unordered_map>
#include <vector>

namespace {
void word(QByteArray& out, int value)
{
    out.append(char(value)).append(char(value >> 8));
}

int bin(QRgb c)
{
    return (qRed(c) >> 3) * 1024 + (qGreen(c) >> 3) * 32 + (qBlue(c) >> 3);
}

// A weighted median cut per frame. Give both sides of visible boundaries
// extra votes so small adjacent grains compete with large uniform faces.
// One lookup per RGB bin, without dithering or temporal noise.
QByteArray quantize(const QImage& image, QByteArray& palette)
{
    struct Sample {
        int weight = 0;
        std::array<qint64, 3> rgb{};
    };
    std::vector<Sample> histogram(32768);
    std::vector<int> used;
    QByteArray pixels(image.width() * image.height(), char(0));
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        const auto* above = y ? reinterpret_cast<const QRgb*>(image.constScanLine(y-1)) : row;
        const auto* below = y+1 < image.height() ? reinterpret_cast<const QRgb*>(image.constScanLine(y+1)) : row;
        for (int x = 0; x < image.width(); ++x) {
            const QRgb c = row[x];
            const int key = bin(c);
            auto& sample = histogram[key];
            if (!sample.weight) used.push_back(key);
            const bool edge = (x && bin(row[x-1]) != key) ||
                              (x+1 < image.width() && bin(row[x+1]) != key) ||
                              bin(above[x]) != key || bin(below[x]) != key;
            const int weight = edge ? 8 : 1;
            sample.weight += weight;
            sample.rgb[0] += weight * qRed(c);
            sample.rgb[1] += weight * qGreen(c);
            sample.rgb[2] += weight * qBlue(c);
        }
    }
    for (int key : used) {
        auto& sample = histogram[key];
        for (auto& channel : sample.rgb) channel /= sample.weight;
    }

    struct Box { int begin, end, axis, weight; qint64 score; };
    auto box = [&](int begin, int end) {
        Box b{begin, end, 0, 0, 0};
        std::array<int, 3> lo{255, 255, 255}, hi{};
        for (int i = begin; i < end; ++i) {
            const auto& s = histogram[used[i]];
            b.weight += s.weight;
            for (int a = 0; a < 3; ++a) {
                lo[a] = std::min(lo[a], int(s.rgb[a]));
                hi[a] = std::max(hi[a], int(s.rgb[a]));
            }
        }
        for (int a = 0; a < 3; ++a) {
            const int range = hi[a] - lo[a];
            const qint64 score = qint64(b.weight) * range * range;
            if (score > b.score) { b.score = score; b.axis = a; }
        }
        return b;
    };
    std::vector<Box> boxes{box(0, int(used.size()))};
    while (boxes.size() < 256) {
        auto it = std::max_element(boxes.begin(), boxes.end(),
                                   [](const Box& a, const Box& b) { return a.score < b.score; });
        if (!it->score) break;
        const Box b = *it;
        std::sort(used.begin() + b.begin, used.begin() + b.end, [&](int i, int j) {
            const auto d = histogram[i].rgb[b.axis] - histogram[j].rgb[b.axis];
            return d ? d < 0 : i < j;
        });
        int mid = b.begin, sum = 0;
        while (mid < b.end - 1 && sum * 2 < b.weight)
            sum += histogram[used[mid++]].weight;
        *it = box(b.begin, mid);
        boxes.push_back(box(mid, b.end));
    }
    palette = QByteArray(768, 0);
    std::vector<char> indices(histogram.size());
    for (int k = 0; k < int(boxes.size()); ++k) {
        const Box& b = boxes[k];
        std::array<qint64, 3> sum{};
        for (int i = b.begin; i < b.end; ++i) {
            indices[used[i]] = char(k);
            const auto& s = histogram[used[i]];
            for (int a = 0; a < 3; ++a) sum[a] += s.rgb[a] * s.weight;
        }
        for (int a = 0; a < 3; ++a) palette[3*k+a] = char(sum[a] / b.weight);
    }
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            pixels[y * image.width() + x] = indices[bin(row[x])];
    }
    return pixels;
}

// GIF LZW, least significant bit first. The decoder adds a dictionary
// entry one code later than the encoder, including at the final prefix.
QByteArray compressPixels(const QByteArray& pixels)
{
    constexpr int clear = 256, end = 257;
    int width = 9, next = 258, bits = 0;
    unsigned buffer = 0;
    QByteArray data;
    auto put = [&](int code) {
        buffer |= unsigned(code) << bits;
        bits += width;
        while (bits >= 8) {
            data.append(char(buffer));
            buffer >>= 8;
            bits -= 8;
        }
        if (next == (1 << width) && width < 12) ++width;
    };
    std::unordered_map<int, int> dictionary;
    dictionary.reserve(4096);
    put(clear);
    int prefix = uchar(pixels[0]);
    for (qsizetype i = 1; i < pixels.size(); ++i) {
        const int c = uchar(pixels[i]);
        const int key = (prefix << 8) | c;
        auto it = dictionary.find(key);
        if (it != dictionary.end()) {
            prefix = it->second;
            continue;
        }
        put(prefix);
        if (next < 4096) {
            dictionary.emplace(key, next++);
        } else {
            put(clear);
            dictionary.clear();
            next = 258;
            width = 9;
        }
        prefix = c;
    }
    put(prefix);
    put(end);
    if (bits) data.append(char(buffer));
    return data;
}

QByteArray encode(QImage image, int delay)
{
    QByteArray palette;
    image = image.convertToFormat(QImage::Format_RGB32);
    if (image.isNull()) return {};
    const auto pixels = quantize(image, palette);
    const auto data = compressPixels(pixels);
    QByteArray out("\x21\xf9\x04\x04", 4);
    word(out, delay);
    out.append("\0\0\x2c\0\0\0\0", 7);
    word(out, image.width());
    word(out, image.height());
    out.append(char(0x87)).append(palette).append(char(8));
    for (qsizetype i = 0; i < data.size(); i += 255) {
        const int n = int(std::min<qsizetype>(255, data.size() - i));
        out.append(char(n)).append(data.constData() + i, n);
    }
    return out.append(char(0));
}
} // namespace

bool gif::write(const QString& path, const Settings& s,
                const std::function<QImage(int)>& render,
                const std::function<bool(int)>& progress, QString& error)
{
    error.clear();
    if (s.frames < 2 || s.fps < 1 || s.fps > 100 || s.size < 1 || s.size > 4096) {
        error = QStringLiteral("Invalid GIF dimensions, frame count or frame rate");
        return false;
    }
    QSaveFile file(path);
    auto failed = [&] { error = file.errorString(); return false; };
    if (!file.open(QIODevice::WriteOnly)) return failed();
    QByteArray header("GIF89a");
    word(header, s.size);
    word(header, s.size);
    header.append("\x70\0\0", 3);
    if (s.loop) header.append("\x21\xff\x0bNETSCAPE2.0\x03\x01\0\0\0", 19);
    if (file.write(header) != header.size()) return failed();

    auto time = [&](qint64 k) { return (k * 100 + s.fps / 2) / s.fps; };
    for (int k = 0; k < s.frames; ++k) {
        if (!progress(k)) return false;
        const QImage frame = render(k);
        if (frame.size() != QSize(s.size, s.size)) {
            error = QStringLiteral("Could not render GIF frame %1. Check the OpenGL context and available memory.").arg(k + 1);
            return false;
        }
        // Keep only one frame in flight. Its implicitly shared pixels are
        // owned by the task, which never accesses the view or the grid.
        QEventLoop loop;
        QFutureWatcher<QByteArray> watcher;
        QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run(encode, frame, int(time(k+1) - time(k))));
        loop.exec();
        if (!watcher.isFinished()) return false;
        QByteArray bytes;
        try {
            bytes = watcher.result();
        } catch (const QException&) {
            error = QStringLiteral("GIF encoding failed at frame %1").arg(k + 1);
            return false;
        }
        if (bytes.isEmpty()) {
            error = QStringLiteral("Not enough memory to convert the GIF frame");
            return false;
        }
        if (file.write(bytes) != bytes.size()) return failed();
    }
    if (!progress(s.frames)) return false;
    if (!file.putChar(';') || !file.commit()) return failed();
    return true;
}
