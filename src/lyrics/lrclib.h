#pragma once
#include <optional>
#include <string>

#include "lyrics/lrc.h"

namespace ly {

std::optional<Lines> lrclib_lyrics(const std::string& title, const std::string& artist, const std::string& album,
                                   double dur);

}
