#ifndef GIFENCODER_H
#define GIFENCODER_H

#include <QImage>
#include <functional>

namespace gif {
enum class Mode { Generation, Animation, Turntable };

struct Settings {
    int frames = 60;
    int fps = 15;
    int size = 720;
    bool rotate = false;
    bool loop = true;
    Mode mode = Mode::Generation;

    // Shared by the command line and the saved toolbar settings.
    QString setOption(const QString& key, const QString& value)
    {
        if (key == "mode") {
            if (value == "generation") mode = Mode::Generation;
            else if (value == "animation") mode = Mode::Animation;
            else if (value == "turntable") mode = Mode::Turntable;
            else return QStringLiteral("--gif_mode expects generation, animation or turntable");
            return {};
        }
        auto number = [&](int min, int max, auto& field) -> QString {
            bool ok = false;
            const int n = value.toInt(&ok);
            if (!ok || n < min || n > max)
                return QStringLiteral("--gif_%1 expects an integer in %2..%3").arg(key).arg(min).arg(max);
            if (key == "frames" && n == 1)
                return QStringLiteral("--gif_frames expects 0 (all states) or 2..10000");
            field = n;
            return {};
        };
        if (key == "frames") return number(0, 10000, frames);
        if (key == "fps") return number(1, 100, fps);
        if (key == "size") return number(16, 4096, size);
        if (key == "loop") return number(0, 1, loop);
        if (key == "rotate") return number(0, 1, rotate);
        return QStringLiteral("Unknown GIF option");
    }

    int playbackCount(int states) const
    {
        if (mode == Mode::Turntable) return frames ? frames : 1;
        return frames ? qMin(frames, states) : states;
    }

    // One GIF delay unit is 10 ms. Merged views retain this cumulative time.
    double duration(int count) const { return ((qint64(count) * 100 + fps / 2) / fps) / 100.0; }
};

// Rendering and progress stay on the caller's thread. Returning false from
// progress cancels publication and leaves error empty.
bool write(const QString& path, const Settings& settings,
           const std::function<QImage(int)>& render,
           const std::function<bool(int)>& progress, QString& error);
}

#endif
