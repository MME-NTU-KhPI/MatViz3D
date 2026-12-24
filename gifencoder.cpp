#include "gifencoder.h"
#include <QEventLoop>
#include <QFutureWatcher>
#include <QSaveFile>
#include <QtConcurrentRun>
#include <algorithm>
#include <array>
#include <numeric>
#include <unordered_map>
#include <vector>

namespace {
void word(QByteArray& out, int value)
{
    out.append(char(value)).append(char(value >> 8));
}

int channel(QRgb color, int axis)
{
    return (color >> (8 * axis)) & 255;
}

// Keep exact RGB values through palette selection. In particular two adjacent
// colours in the same 5-bit bin can still be represented independently.
QByteArray quantize(const QImage& image, QByteArray& palette)
{
    struct Sample {
        QRgb color;
        int weight;
        int index;
    };
    std::unordered_map<QRgb, int> lookup;
    std::vector<Sample> samples;
    // Bound the histogram even for a 4096² view with millions of distinct
    // shades. Only unusually rich frames need the six-bit fallback.
    auto histogram = [&](QRgb mask) {
        for (int y = 0; y < image.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            const auto* above = y ? reinterpret_cast<const QRgb*>(image.constScanLine(y-1)) : row;
            const auto* below = y+1 < image.height() ? reinterpret_cast<const QRgb*>(image.constScanLine(y+1)) : row;
            for (int x = 0; x < image.width(); ++x) {
                const QRgb c = row[x];
                auto [it, inserted] = lookup.try_emplace(c & mask, int(samples.size()));
                if (inserted) {
                    if (mask == 0xffffffffu && samples.size() == 65536) return false;
                    samples.push_back({c, 0, it->second});
                }
                // Give visible transitions extra weight without treating every
                // one-level shading gradient as a grain boundary.
                const auto edge = [c](QRgb other) {
                    return std::abs(qRed(c) - qRed(other)) + std::abs(qGreen(c) - qGreen(other))
                         + std::abs(qBlue(c) - qBlue(other)) >= 24;
                };
                const bool boundary = (x && edge(row[x-1])) || (x+1 < image.width() && edge(row[x+1]))
                                   || edge(above[x]) || edge(below[x]);
                samples[it->second].weight += boundary ? 4 : 1;
            }
        }
        return true;
    };
    QRgb mask = 0xffffffffu;
    if (!histogram(mask)) {
        lookup.clear();
        samples.clear();
        mask = 0xfffcfcfcu;
        histogram(mask);
    }

    // Split along the channel with the largest weighted squared error.
    // Use sample IDs for sorting so that the pixel lookup stays valid.
    struct Box { int begin, end, axis, weight; qint64 score; };
    std::vector<int> order(samples.size());
    std::iota(order.begin(), order.end(), 0);
    auto box = [&](int begin, int end) {
        Box b{begin, end, 0, 0, 0};
        std::array<qint64, 3> sum{}, squares{};
        for (int i = begin; i < end; ++i) {
            const auto& s = samples[order[i]];
            b.weight += s.weight;
            for (int a = 0; a < 3; ++a) {
                const int v = channel(s.color, a);
                sum[a] += qint64(v) * s.weight;
                squares[a] += qint64(v*v) * s.weight;
            }
        }
        for (int a = 0; a < 3; ++a) {
            const qint64 score = squares[a] - qint64(double(sum[a]) * sum[a] / b.weight);
            if (score > b.score) { b.score = score; b.axis = a; }
        }
        return b;
    };

    palette = QByteArray(768, 0);
    if (samples.size() > 256) {
        std::vector<Box> boxes{box(0, int(order.size()))};
        while (boxes.size() < 256) {
            auto it = std::max_element(boxes.begin(), boxes.end(),
                                       [](const Box& a, const Box& b) { return a.score < b.score; });
            const Box b = *it;
            std::sort(order.begin() + b.begin, order.begin() + b.end, [&](int i, int j) {
                const int d = channel(samples[i].color, b.axis) - channel(samples[j].color, b.axis);
                return d ? d < 0 : i < j;
            });
            int mid = b.begin, sum = 0;
            while (mid < b.end - 1 && sum * 2 < b.weight)
                sum += samples[order[mid++]].weight;
            *it = box(b.begin, mid);
            boxes.push_back(box(mid, b.end));
        }
        for (int k = 0; k < 256; ++k)
            for (int i = boxes[k].begin; i < boxes[k].end; ++i)
                samples[order[i]].index = k;
    }

    // Box boundaries rarely coincide with the closest palette colour.
    // Refine weighted means and remap each distinct shade, never dither.
    std::array<QRgb, 256> colors{};
    for (int pass = 0; pass < 3; ++pass) {
        std::array<std::array<qint64, 3>, 256> sum{};
        std::array<int, 256> weight{};
        for (const auto& s : samples) {
            weight[s.index] += s.weight;
            for (int a = 0; a < 3; ++a)
                sum[s.index][a] += qint64(channel(s.color, a)) * s.weight;
        }
        for (int k = 0; k < 256; ++k) {
            if (!weight[k]) continue;
            auto mean = [&](int a) { return int((sum[k][a] + weight[k]/2) / weight[k]); };
            colors[k] = qRgb(mean(2), mean(1), mean(0));
        }
        if (samples.size() <= 256) break;
        bool changed = false;
        for (auto& s : samples) {
            int best = 3*256*256, index = 0;
            for (int k = 0; k < 256; ++k) {
                const int r = qRed(s.color) - qRed(colors[k]);
                const int g = qGreen(s.color) - qGreen(colors[k]);
                const int b = qBlue(s.color) - qBlue(colors[k]);
                const int distance = r*r + g*g + b*b;
                if (distance < best) { best = distance; index = k; }
            }
            changed |= index != s.index;
            s.index = index;
        }
        if (!changed) break;
    }
    for (int k = 0; k < 256; ++k) {
        palette[3*k] = char(qRed(colors[k]));
        palette[3*k+1] = char(qGreen(colors[k]));
        palette[3*k+2] = char(qBlue(colors[k]));
    }
    QByteArray pixels(image.width() * image.height(), char(0));
    for (int y = 0; y < image.height(); ++y) {
        const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
        for (int x = 0; x < image.width(); ++x)
            pixels[y * image.width() + x] = char(samples[lookup.at(row[x] & mask)].index);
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
    if (s.frames < 1 || s.fps < 1 || s.fps > 100 || s.size < 1 || s.size > 4096) {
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
    QImage previous;
    int start = 0;
    for (int k = 0; k <= s.frames; ++k) {
        QImage frame;
        if (k < s.frames) {
            if (!progress(k)) return false;
            frame = render(k);
            if (frame.size() != QSize(s.size, s.size)) {
                error = QStringLiteral("Could not render GIF frame %1. Check the OpenGL context and available memory.").arg(k + 1);
                return false;
            }
            // Compare rendered pixels so a moving camera still gets its views.
            // Split long holds before the GIF delay overflows 16 bits.
            if (k == 0) {
                previous = frame;
                continue;
            }
            if (time(k+1) - time(start) <= 65535 && frame == previous) continue;
        }
        // Keep only one frame in flight. Its implicitly shared pixels are
        // owned by the task, which never accesses the view or the grid.
        QEventLoop loop;
        QFutureWatcher<QByteArray> watcher;
        QObject::connect(&watcher, &QFutureWatcherBase::finished, &loop, &QEventLoop::quit);
        watcher.setFuture(QtConcurrent::run(encode, previous, int(time(k) - time(start))));
        loop.exec();
        if (!watcher.isFinished()) return false;
        QByteArray bytes;
        try {
            bytes = watcher.result();
        } catch (const QException&) {
            error = QStringLiteral("GIF encoding failed at frame %1").arg(start + 1);
            return false;
        }
        if (bytes.isEmpty()) {
            error = QStringLiteral("Not enough memory to convert the GIF frame");
            return false;
        }
        if (file.write(bytes) != bytes.size()) return failed();
        previous = frame;
        start = k;
    }
    if (!progress(s.frames)) return false;
    if (!file.putChar(';') || !file.commit()) return failed();
    return true;
}
