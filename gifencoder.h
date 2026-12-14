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
};

// Rendering and progress stay on the caller's thread. Returning false from
// progress cancels publication and leaves error empty.
bool write(const QString& path, const Settings& settings,
           const std::function<QImage(int)>& render,
           const std::function<bool(int)>& progress, QString& error);
}

#endif
