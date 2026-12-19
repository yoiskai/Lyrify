#pragma once
#include <memory>
#include <string>

namespace ly {

struct ThumbRef;

struct Snap {
    std::string title, artist, album;
    double dur = 0.0;
    double pos = 0.0;
    bool playing = false;
    std::shared_ptr<ThumbRef> thumb;
};

}
