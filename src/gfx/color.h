#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <string_view>

namespace ly {

struct Color {
    float r = 0, g = 0, b = 0, a = 1;

    static Color hex(std::string_view s) {
        Color c;
        if (!s.empty() && s[0] == '#') s.remove_prefix(1);
        auto h = [&](size_t i) -> float {
            if (i + 2 > s.size()) return 0;
            unsigned v = 0;
            for (size_t k = i; k < i + 2; ++k) {
                char ch = s[k];
                v <<= 4;
                if (ch >= '0' && ch <= '9') v |= static_cast<unsigned>(ch - '0');
                else if (ch >= 'a' && ch <= 'f') v |= static_cast<unsigned>(ch - 'a' + 10);
                else if (ch >= 'A' && ch <= 'F') v |= static_cast<unsigned>(ch - 'A' + 10);
            }
            return static_cast<float>(v) / 255.0f;
        };
        c.r = h(0);
        c.g = h(2);
        c.b = h(4);
        c.a = s.size() >= 8 ? h(6) : 1.0f;
        return c;
    }
    static Color rgb(int r, int g, int b, float a = 1.0f) { return {r / 255.0f, g / 255.0f, b / 255.0f, a}; }

    Color with_alpha(float al) const { return {r, g, b, al}; }
    int R() const { return static_cast<int>(std::lround(r * 255)); }
    int G() const { return static_cast<int>(std::lround(g * 255)); }
    int B() const { return static_cast<int>(std::lround(b * 255)); }
    uint32_t colorref() const { return static_cast<uint32_t>(R() | (G() << 8) | (B() << 16)); }
    std::string str() const {
        char buf[16];
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", R(), G(), B());
        return buf;
    }
    bool operator==(const Color& o) const { return R() == o.R() && G() == o.G() && B() == o.B() && std::fabs(a - o.a) < 0.002f; }
    bool operator!=(const Color& o) const { return !(*this == o); }
};

inline Color mix(Color a, Color b, double t) {
    float k = static_cast<float>(std::clamp(t, 0.0, 1.0));
    auto ch = [&](float x, float y) { return std::round((x + (y - x) * k) * 255.0f) / 255.0f; };
    return {ch(a.r, b.r), ch(a.g, b.g), ch(a.b, b.b), a.a + (b.a - a.a) * k};
}

inline double ease_out(double t) { return 1 - std::pow(1 - t, 3); }

}
