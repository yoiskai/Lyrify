#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <optional>
#include <wrl/client.h>

#include "app/app.h"
#include "app/intro_sound.h"
#include "core/app_info.h"
#include "core/format.h"
#include "core/paths.h"
#include "core/timeutil.h"

namespace ly::app {

namespace {

constexpr double BEAT0 = 210, BEAT = 326.5;
constexpr double beat(double n) { return BEAT0 + BEAT * n; }
constexpr double HUSH = beat(20);
constexpr double BURST = 9330;
constexpr double QUIET = beat(44);
constexpr double DROP = beat(52);
constexpr double LEAD = 5600;
constexpr double EXIT_MS = 640;
constexpr double SKIP_MS = 420;

std::unique_ptr<IntroSound> g_sound;
int g_sound_gen = 0;

double clamp01(double x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
double seg(double t, double a, double b) { return clamp01((t - a) / (b - a)); }
float eo(double x) { return static_cast<float>(ease_out(clamp01(x))); }
double eio(double x) {
    x = clamp01(x);
    return x < 0.5 ? 4 * x * x * x : 1 - std::pow(-2 * x + 2, 3) / 2;
}
float rnd(int i) {
    double v = std::sin(i * 127.1 + 11.7) * 43758.5453;
    return static_cast<float>(v - std::floor(v));
}

const Color BLACK{0.035f, 0.035f, 0.039f, 1}, PANE{0.075f, 0.075f, 0.082f, 1}, INK{0.95f, 0.95f, 0.95f, 1},
    HOT{0.898f, 0.282f, 0.302f, 1};
float g_shade = 0;
Color tone(const Color& c, float a) {
    a = std::clamp(a, 0.0f, 1.0f);
    return g_shade > 0 ? Color{0, 0, 0, a * g_shade} : c.with_alpha(a);
}
Color ink(float a) { return tone(INK, a); }
Color hot(float a) { return tone(HOT, a); }

gfx::Font cond(float size, int weight = 600, float track = 0) {
    (void)track;
    gfx::Font f;
    f.size = size;
    f.weight = size >= 26 ? 700 : weight >= 600 ? 600 : 400;
    return f;
}
gfx::Font head(float size, float track = 0) {
    gfx::Font f = cond(size);
    f.tracking = size * track;
    return f;
}

struct TermLine {
    std::string s;
    double at;
    double per;
    const char* prompt = nullptr;
    double key(size_t i) const {
        double slow = 0;
        for (size_t q = 0; q < i; ++q) slow += s[q] == ' ' ? 0.9 : s[q + 1] == '\b' && s[q] != '\b' ? 2.6 : 0;
        return at + per * (static_cast<double>(i) + slow + 0.85 * rnd(static_cast<int>(i * 7 + s.size())));
    }
};
std::vector<std::string> output(int kind) {
    std::vector<std::string> l;
    char b[200];
    int id = kind * 5000;
    auto num = [&](int n) { return static_cast<int>(rnd(++id * 13) * n); };
    if (kind == 0) {
        l = {"", "Active Connections", "", "  Proto  Local Address          Foreign Address        State           PID"};
        static const int PORT[] = {135, 445, 5040, 7680, 49664, 49665, 49666, 49667, 49668, 49670};
        static const int PID[] = {1128, 4, 7316, 9452, 884, 728, 1572, 2240, 3396, 856};
        auto row = [&](const std::string& a, const std::string& f, const char* st, int pid) {
            std::snprintf(b, sizeof b, "  TCP    %-22s %-22s %-15s %d", a.c_str(), f.c_str(), st, pid);
            l.push_back(b);
        };
        for (int i = 0; i < 10; ++i) row("0.0.0.0:" + std::to_string(PORT[i]), "0.0.0.0:0", "LISTENING", PID[i]);
        for (int i = 0, port = 49712; i < 34; ++i) {
            port += 1 + num(60);
            static const char* NET[] = {"203.0.113.", "198.51.100.", "192.0.2."};
            float st = rnd(++id);
            row("192.168.1.24:" + std::to_string(port), NET[num(3)] + std::to_string(2 + num(250)) + (rnd(++id) > 0.15f ? ":443" : ":4070"),
                st < 0.7f ? "ESTABLISHED" : st < 0.9f ? "TIME_WAIT" : "CLOSE_WAIT", st < 0.7f || st >= 0.9f ? 4 * (900 + num(4200)) : 0);
        }
    } else if (kind == 1) {
        l = {" Volume in drive C has no label.", " Volume Serial Number is 4A1C-93F2"};
        static const char* DIRS[] = {"", "\\cache", "\\cache\\tiles", "\\data", "\\logs", "\\modules"};
        static const char* EXT[] = {"", ".bin", ".tile", ".json", ".log", ".dll"};
        static const char* NAMES[] = {"lyrics", "discord", "roblox", "games", "tiktok", "facebook", "overlay", "render", "audio", "session", "index", "warsaw", "covers", "stats"};
        for (int d = 0; d < 6; ++d) {
            l.push_back("");
            l.push_back(std::string(" Directory of C:\\Yoizentra") + DIRS[d]);
            l.push_back("");
            auto stamp = [&] {
                std::snprintf(b, sizeof b, "12/%02d/2026  %02d:%02d %s    ", 2 + num(17), 1 + num(12), num(60), num(2) ? "AM" : "PM");
                return std::string(b);
            };
            l.push_back(stamp() + "<DIR>          .");
            l.push_back(stamp() + "<DIR>          ..");
            int files = d == 0 ? 2 : 6 + num(5);
            long long sum = 0;
            if (d == 0)
                for (const char* n : {"cache", "data", "logs", "modules"}) l.push_back(stamp() + "<DIR>          " + n);
            for (int i = 0; i < files; ++i) {
                int size = d == 0 ? (i ? 4788224 : 3121) : 900 + num(900000);
                sum += size;
                std::string n = d == 0 ? (i ? "Yoizentra.exe" : "config.json") : d == 2 ? "14_" + std::to_string(9140 + i) + "_" + std::to_string(5380 + num(12)) + EXT[d] : std::string(NAMES[(i + d * 3) % 14]) + EXT[d];
                std::snprintf(b, sizeof b, "%14s ", commas(size).c_str());
                const std::string bytes = b;
                l.push_back(stamp() + bytes + n);
            }
            std::snprintf(b, sizeof b, "%16d File(s) %14s bytes", files, commas(static_cast<int>(sum)).c_str());
            l.push_back(b);
        }
    } else {
        static const char* MOD[] = {"lyrics", "discord", "roblox", "games", "tiktok", "facebook"};
        int ms = 112;
        for (int i = 0; i < 84; ++i) {
            ms += 2 + num(16);
            std::string m;
            char q[140];
            if (i == 0) m = "core      Yoizentra " + std::string(APP_VERSION) + " starting";
            else if (i == 1) m = "core      config loaded from C:\\Yoizentra\\config.json";
            else if (i < 14) {
                const char* n = MOD[(i - 2) / 2];
                if (i % 2) std::snprintf(q, sizeof q, "%-9s ready in %d ms", n, 3 + num(40));
                else std::snprintf(q, sizeof q, "%-9s loading modules\\%s.dll", n, n);
                m = q;
            } else if (i < 19) {
                static const char* N[] = {"net       resolving sat-04", "net       connecting to sat-04:443", "net       TLS 1.3 handshake complete", "sat       link established, signal 94%", "sat       requesting imagery 52.2297 N 21.0122 E"};
                m = N[i - 14];
            } else {
                std::snprintf(q, sizeof q, "map       tile 14/%d/%d  %d KB  %d ms", 9140 + (i - 19) % 9, 5380 + (i - 19) / 9, 14 + num(70), 6 + num(38));
                m = q;
            }
            std::snprintf(b, sizeof b, "09:41:%02d.%03d  INFO   ", 7 + ms / 1000, ms % 1000);
            l.push_back(b + m);
        }
    }
    return l;
}
const std::vector<TermLine>& terminal() {
    static const std::vector<TermLine> v = [] {
        std::vector<TermLine> l = {
            {"Microsoft Windows [Version 10.0.19045.5247]", 190, 0},
            {"(c) Microsoft Corporation. All rights reserved.", 190, 0},
            {"", 190, 0},
        };
        auto print = [&](int kind, double a, double b) {
            auto out = output(kind);
            std::vector<double> at;
            double sum = 0;
            for (size_t i = 0; i < out.size(); ++i) {
                at.push_back(sum);
                int id = static_cast<int>(i);
                sum += rnd(id * 5 + kind) > 0.93f ? 11 : i % 3 == 2 ? 1 + rnd(id * 3 + kind * 7) : 0;
            }
            for (size_t i = 0; i < out.size(); ++i) l.push_back({out[i], a + (b - a) * at[i] / std::max(1.0, sum), 0});
        };
        l.push_back({"cd C:\\Yoizentra", 700, 52, "C:\\Users\\user>"});
        l.push_back({"", 1560, 0});
        l.push_back({"netsa\btat -ano", 1780, 50, "C:\\Yoizentra>"});
        print(0, 2860, 3330);
        l.push_back({"", 3330, 0});
        l.push_back({"dir /s", 3560, 56, "C:\\Yoizentra>"});
        print(1, 4100, 4600);
        l.push_back({"", 4600, 0});
        l.push_back({"Yoizentra.exe", 4720, 42, "C:\\Yoizentra>"});
        print(2, 5330, 6150);
        return l;
    }();
    return v;
}
gfx::Image::Ptr cmd_icon(int px) {
    wchar_t dir[MAX_PATH];
    UINT n = GetSystemDirectoryW(dir, MAX_PATH);
    if (!n || n >= MAX_PATH) return nullptr;
    HICON ic = nullptr;
    UINT got = PrivateExtractIconsW((std::wstring(dir) + L"\\cmd.exe").c_str(), 0, px, px, &ic, nullptr, 1, 0);
    if (!ic || got == 0 || got == UINT_MAX) return nullptr;
    BITMAPINFO bi{};
    bi.bmiHeader.biSize = sizeof bi.bmiHeader;
    bi.bmiHeader.biWidth = px;
    bi.bmiHeader.biHeight = -px;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    void* bits = nullptr;
    gfx::Image::Ptr img;
    HDC dc = CreateCompatibleDC(nullptr);
    if (HBITMAP bm = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0)) {
        HGDIOBJ old = SelectObject(dc, bm);
        std::memset(bits, 0, static_cast<size_t>(px) * px * 4);
        DrawIconEx(dc, 0, 0, ic, px, px, 0, nullptr, DI_NORMAL);
        GdiFlush();
        auto* q = static_cast<const uint32_t*>(bits);
        img = gfx::Image::from_pixels(px, px, std::vector<uint32_t>(q, q + static_cast<size_t>(px) * px));
        SelectObject(dc, old);
        DeleteObject(bm);
    }
    DeleteDC(dc);
    DestroyIcon(ic);
    return img;
}

struct Move {
    Canvas& c;
    D2D1_MATRIX_3X2_F old{};
    Move(Canvas& cv, float dx, float dy, float k = 1, float cx = 0, float cy = 0) : c(cv) {
        c.rt()->GetTransform(&old);
        c.rt()->SetTransform(D2D1::Matrix3x2F::Scale(k, k, D2D1::Point2F(cx, cy)) * D2D1::Matrix3x2F::Translation(dx, dy) * old);
    }
    ~Move() { c.rt()->SetTransform(old); }
};

void paint_y(Canvas& c, float cx, float cy, float size, Color col) {
    c.fill_svg("M700 90 L930 90 L470 934 L240 934 Z M94 90 L324 90 L462 392 L352 592 Z", 1024, 1024,
               {cx - size / 2, cy - size / 2, size, size}, col);
}

constexpr int PARTS = 6;

struct LonLat {
    float lon, lat;
};
const std::vector<std::vector<LonLat>>& continents() {
    static const std::vector<std::vector<LonLat>> v = {
        {{-168, 66}, {-156, 71}, {-128, 70}, {-110, 68}, {-95, 69}, {-82, 67}, {-94, 60}, {-92, 57}, {-82, 55}, {-79, 52}, {-76, 62}, {-65, 59},
         {-56, 52}, {-65, 48}, {-70, 43}, {-76, 35}, {-81, 31}, {-80, 25}, {-84, 30}, {-97, 28}, {-97, 20}, {-91, 18}, {-87, 21}, {-88, 16},
         {-83, 10}, {-78, 8}, {-85, 11}, {-95, 16}, {-105, 20}, {-110, 30}, {-117, 33}, {-124, 40}, {-124, 48}, {-133, 56}, {-145, 60}, {-158, 57}, {-165, 62}},
        {{-55, 60}, {-43, 60}, {-22, 70}, {-20, 80}, {-35, 83}, {-60, 81}, {-72, 78}, {-55, 70}},
        {{-78, 8}, {-72, 12}, {-60, 9}, {-50, 1}, {-35, -6}, {-39, -15}, {-48, -26}, {-57, -36}, {-65, -42}, {-68, -54}, {-74, -52}, {-72, -32}, {-70, -18}, {-81, -5}},
        {{-6, 35}, {10, 37}, {20, 32}, {32, 31}, {38, 20}, {43, 11}, {51, 12}, {40, -4}, {40, -15}, {33, -26}, {27, -34}, {18, -34}, {12, -18},
         {13, -5}, {9, 4}, {-5, 5}, {-13, 9}, {-17, 15}, {-16, 24}},
        {{-9, 37}, {-9, 43}, {-2, 44}, {-2, 48}, {4, 52}, {9, 55}, {10, 58}, {5, 59}, {12, 65}, {25, 71}, {40, 67}, {45, 68}, {68, 73}, {80, 73},
         {105, 78}, {130, 73}, {160, 70}, {180, 68}, {178, 63}, {163, 60}, {160, 52}, {155, 58}, {142, 59}, {137, 54}, {140, 48}, {130, 42},
         {128, 35}, {125, 39}, {118, 39}, {122, 31}, {117, 23}, {108, 20}, {109, 12}, {104, 9}, {100, 13}, {103, 2}, {98, 9}, {97, 16}, {91, 22},
         {80, 15}, {78, 8}, {73, 17}, {70, 22}, {60, 25}, {57, 26}, {50, 30}, {56, 25}, {59, 22}, {52, 16}, {43, 13}, {39, 21}, {34, 28},
         {35, 36}, {27, 37}, {29, 41}, {41, 42}, {38, 46}, {30, 46}, {28, 42}, {23, 38}, {20, 40}, {13, 45}, {18, 40}, {15, 38}, {9, 44}, {3, 42}, {-2, 37}},
        {{-5, 50}, {1, 51}, {0, 54}, {-3, 58}, {-6, 57}, {-4, 54}},
        {{-10, 52}, {-6, 52}, {-6, 55}, {-9, 54}},
        {{130, 32}, {136, 34}, {141, 36}, {142, 43}, {145, 44}, {140, 43}, {139, 38}, {132, 35}},
        {{95, 5}, {98, 4}, {104, -2}, {106, -6}},
        {{109, 1}, {117, 6}, {119, 1}, {115, -4}, {110, -3}},
        {{131, -1}, {141, -3}, {150, -10}, {140, -8}},
        {{114, -22}, {122, -18}, {130, -12}, {136, -12}, {140, -17}, {142, -11}, {146, -19}, {153, -26}, {150, -37}, {140, -38}, {131, -32}, {116, -35}},
        {{44, -17}, {50, -15}, {47, -25}, {44, -24}},
        {{173, -35}, {178, -38}, {168, -47}, {167, -45}, {173, -41}},
        {{-24, 65}, {-14, 65}, {-18, 63}},
    };
    return v;
}
bool on_land(float lon, float lat) {
    for (auto& p : continents()) {
        bool in = false;
        for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++)
            if ((p[i].lat > lat) != (p[j].lat > lat) && lon < (p[j].lon - p[i].lon) * (lat - p[i].lat) / (p[j].lat - p[i].lat) + p[i].lon) in = !in;
        if (in) return true;
    }
    return false;
}
constexpr float RAD = 3.14159265f / 180;

struct P2 {
    float x, y;
};
struct Town {
    struct Shape {
        int kind = 0;
        float up = 0;
        float x = 0, y = 0, far_out = 0, size = 0;
        float len = 0;
        std::vector<P2> p;
    };
    std::vector<Shape> areas, roads, houses;
    int target[PARTS] = {};
};
const Town& town_map() {
    static const Town t = [] {
        Town m;
        HRSRC rs = FindResourceW(nullptr, L"WARSAW", MAKEINTRESOURCEW(10)  );
        HGLOBAL h = rs ? LoadResource(nullptr, rs) : nullptr;
        const BYTE* d = h ? static_cast<const BYTE*>(LockResource(h)) : nullptr;
        const size_t size = rs ? SizeofResource(nullptr, rs) : 0;
        size_t at = 16 + 2 * PARTS;
        if (!d || size < at || std::memcmp(d, "YMAP", 4) != 0) return m;
        uint32_t n[3];
        std::memcpy(n, d + 4, sizeof n);
        for (int i = 0; i < PARTS; ++i) {
            uint16_t v;
            std::memcpy(&v, d + 16 + 2 * i, 2);
            m.target[i] = v;
        }
        std::vector<Town::Shape>* into[3] = {&m.areas, &m.roads, &m.houses};
        for (int part = 0; part < 3; ++part) {
            for (uint32_t i = 0; i < n[part]; ++i) {
                uint16_t head[2];
                if (at + 4 > size) return m;
                std::memcpy(head, d + at, 4);
                at += 4;
                if (at + head[1] * 4u > size) return m;
                Town::Shape s;
                s.kind = head[0];
                float a2 = 0;
                for (int q = 0; q < head[1]; ++q, at += 4) {
                    int16_t v[2];
                    std::memcpy(v, d + at, 4);
                    P2 o{v[0] / 100.0f, v[1] / 100.0f};
                    if (q) s.len += std::hypot(o.x - s.p.back().x, o.y - s.p.back().y);
                    s.p.push_back(o);
                    s.x += o.x / head[1];
                    s.y += o.y / head[1];
                }
                for (size_t q = 0, w = s.p.size() - 1; q < s.p.size(); w = q++) {
                    s.far_out = std::max(s.far_out, std::hypot(s.p[q].x - s.x, s.p[q].y - s.y));
                    a2 += s.p[w].x * s.p[q].y - s.p[q].x * s.p[w].y;
                }
                s.size = std::fabs(a2) / 2;
                if (part == 2) s.up = std::min(2.3f, head[0] / 600.0f);
                into[part]->push_back(std::move(s));
            }
        }
        return m;
    }();
    return t;
}

enum class Leg { Dive, Hop, Spin, Step, Drone, Crash, Out };
struct Stop {
    double n;
    float x, y;
    float rot;
    Leg leg;
};
constexpr Stop STOPS[] = {{6, -5.65f, -0.20f, -16, Leg::Dive},
                          {13, -7.62f, -7.92f, 12, Leg::Hop},
                          {20, 1.44f, -16.54f, 34, Leg::Step},
                          {28, 0.86f, -2.73f, -20, Leg::Crash},
                          {34, 7.68f, -8.28f, -20, Leg::Drone},
                          {39, 11.55f, 15.00f, 68, Leg::Spin},
                          {44, 2, -4, 0, Leg::Out}};
constexpr int N_STOPS = static_cast<int>(std::size(STOPS));
constexpr double LEG_IN = 450, LEG_OUT = 380;

struct Cam {
    double x = 0, y = 0, z = 0, rot = 0;
    double focus = 0;
};

Cam at_stop(int i, double t, double close, double far_off) {
    const Stop& s = STOPS[i];
    double b = beat(s.n);
    Cam c{s.x, s.y, close, s.rot, 1};
    if (s.leg == Leg::Out) {
        c.z = far_off + 0.10 * seg(t, b, DROP);
        double rush = seg(t, DROP - 520, DROP + EXIT_MS * 0.6);
        c.z += 3.6 * rush * rush * rush;
        c.rot += 7 * seg(t, b, DROP) + 40 * rush * rush;
        c.focus = 0;
        return c;
    }
    c.z += 0.05 * (t - b) / BEAT;
    if (s.leg == Leg::Step) {
        for (double h : {7050.0, 7700.0, 8360.0}) c.z -= 0.6 * (1 - eo(seg(t, h - 20, h + 260)));
    } else {
        for (int k = 1; k <= 3; ++k) c.z += 0.12 * eo(seg(t, b + 2 * k * BEAT - 20, b + 2 * k * BEAT + 260));
    }
    c.rot += 2.2 * (t - b) / BEAT;
    return c;
}

Cam camera(double t, double close, double far_off) {
    Cam c = at_stop(0, t, close, far_off);
    c.z -= 3.1;
    c.rot -= 75;
    c.focus = 0;
    for (int i = 0; i < N_STOPS; ++i) {
        double b = beat(STOPS[i].n), slow = STOPS[i].leg == Leg::Out ? 1.5 : 1;
        double u = eio(seg(t, b - LEG_IN * slow, b + LEG_OUT * slow));
        if (u <= 0) break;
        Cam d = at_stop(i, t, close, far_off);
        double arch = std::sin(3.14159265 * u);
        double dip = STOPS[i].leg == Leg::Hop ? -1.25 : STOPS[i].leg == Leg::Spin ? -0.8 : STOPS[i].leg == Leg::Crash ? 1.3 : 0;
        c = {c.x + (d.x - c.x) * u, c.y + (d.y - c.y) * u, c.z + (d.z - c.z) * u + dip * arch, c.rot + (d.rot - c.rot) * u,
             c.focus + (d.focus - c.focus) * u};
    }
    return c;
}

float kick(double t) {
    if (t < BEAT0) return 0;
    if (t < HUSH || t >= BURST) return static_cast<float>(std::exp(-std::fmod(t - BEAT0, BEAT) / 85));
    float k = 0;
    for (double h : {HUSH, 7050.0, 7700.0, 8360.0, 9010.0})
        if (t >= h) k = static_cast<float>(std::exp(-(t - h) / 150));
    return k;
}

}

class Intro : public Widget {
public:
    explicit Intro(App& a) : app_(a) {
        town_map();
        cmd_icon_ = cmd_icon(static_cast<int>(16 * a.scale() + 0.5f));
        if (const char* h = std::getenv("YOIZENTRA_INTRO")) hold_ = std::atof(h);
        if (const char* f = std::getenv("YOIZENTRA_INTRO_FROM")) from_ = std::atof(f);
        can_skip_ = a.cfg.flag("intro_seen") || a.cfg.flag("tutorial_seen");
        parts_ = {
            {"Lyrics", "Live in your Discord status", a.cat_info("songs")},
            {"Discord", "Your year, wrapped", a.cat_info("wrapped")},
            {"Roblox", "Robux, games and badges", a.cat_info("roblox")},
            {"Free games", "Claimed for you", a.cat_info("games")},
            {"TikTok", "Streaks stay alive", a.cat_info("tiktok")},
            {"Facebook", "Every photo, saved", a.cat_info("facebook")},
        };
        const int N = 11000;
        for (int i = 0; i < N; ++i) {
            float y = 1 - 2 * (i + 0.5f) / N, lat = std::asin(y) / RAD;
            float lon = std::fmod(i * 137.50776f, 360.0f) - 180;
            if (lat > -60 && on_land(lon, lat)) land_.push_back({lon, lat});
        }
    }
    ~Intro() override {
        app_.cancel(timer_);
        if (!done_) {
            if (sound_ && sound_ == g_sound.get()) g_sound.reset();
            App* a = &app_;
            a->after(1, [a] { a->end_intro_look(); });
        }
    }

    void start() {
        t0_ = mono() - from_ / 1000;
        frame();
    }

    bool wants_mouse() const override { return true; }
    bool focusable() const override { return true; }
    Cursor cursor() const override { return Cursor::Arrow; }
    void on_up(const MouseEv&, bool inside) override {
        if (inside) skip();
    }
    bool on_key(unsigned, bool, bool) override {
        skip();
        return true;
    }
    void on_focus(bool) override {}

    void paint(Canvas& c) override {
        double t = hold_ >= 0 ? hold_ - LEAD : now_ms();
        double out_at = out_start(), out_ms = out_len();
        float open = hold_ >= 0 ? static_cast<float>(seg(t, out_at, out_at + out_ms)) : std::clamp(app_.reveal_, 0.0f, 1.0f);
        if (timing_) {
            double n = mono();
            if (last_paint_ > 0) gaps_.push_back((n - last_paint_) * 1000);
            last_paint_ = n;
        }
        c.push_clip(rect);
        if (open < 1) {
            float gone = static_cast<float>(seg(t, out_at, out_at + out_ms * 0.55));
            if (gone <= 0) {
                pieces(c, t);
            } else if (gone < 1) {
                c.push_layer(rect, 0, 1 - gone);
                {
                    Move m(c, 0, 0, 1 + 1.6f * gone * gone, rect.cx(), rect.cy());
                    pieces(c, t);
                }
                c.pop_layer();
            }
        }
        if (open > 0 && open < 1) {
            RectF w = App::reveal_rect(rect, open);
            float fl = static_cast<float>(1 - seg(t, out_at, out_at + out_ms * 0.5));
            if (!skipped()) c.fill_rect(w, ink(0.7f * fl * fl));
            c.stroke_rrect(w, 0, ink(0.8f * (1 - open)), 1.5f);
            paint_brackets(c, w, ink(1 - open * open * open), 3, 34, 5);
        }
        c.pop_clip();
    }

private:
    struct Part {
        std::string title, sub;
        App::CatInfo info;
    };

    void pieces(Canvas& c, double t) {
        {
            Move m(c, 1, 1.5f);
            g_shade = 0.6f;
            world(c, t);
        }
        g_shade = 0;
        world(c, t);
        static constexpr float OFF[][3] = {{-1, -1, 0.42f}, {1, -1, 0.42f}, {-1, 1, 0.42f}, {1, 1, 0.42f}, {0, 3, 0.35f}};
        for (auto& o : OFF) {
            Move m(c, o[0], o[1]);
            g_shade = o[2];
            front(c, t);
        }
        g_shade = 0;
        front(c, t);
    }

    float scale() const { return 0.77f * std::clamp(std::min(rect.w / 1000.0f, rect.h / 640.0f), 0.6f, 1.35f); }
    Cam cam(double t) const {
        return camera(t, std::log(96.0 * scale()), std::log(std::min(rect.w / 31.0, rect.h / 20.0)));
    }
    void aim(const Cam& m, float k, float& x, float& y) const {
        x = rect.cx() - 195 * k * static_cast<float>(m.focus);
        y = rect.cy() - 92 * k * static_cast<float>(m.focus);
    }
    float edge(float x, float y, float by = 80) const {
        return std::clamp(std::min({x - rect.x, rect.r() - x, y - rect.y, rect.b() - y}) / by, 0.0f, 1.0f);
    }

    void world(Canvas& c, double t) {
        const float k = scale(), hit = kick(t);
        const double b = beat(STOPS[0].n);
        Cam m = cam(t);
        float a = static_cast<float>(seg(t, b - 190, b + 30));
        if (a > 0) {
            a *= 1 - 0.5f * static_cast<float>(seg(t, QUIET - 100, QUIET + 400));
            city(c, t, m, k, a, hit);
        }
        if (t < b + 60) globe(c, t, k, hit);
    }

    void globe(Canvas& c, double t, float k, float hit) {
        const double b = beat(STOPS[0].n);
        double dive = seg(t, b - 520, b + 60);
        float al = eo(seg(t, 40, 420)) * static_cast<float>(1 - seg(dive, 0.55, 1));
        if (al <= 0.01f) return;
        float R = 178 * k * (0.6f + 0.4f * eo(seg(t, 40, 620))) * static_cast<float>(std::exp(3.0 * dive * dive)) * (1 + 0.012f * hit);
        float cx = rect.cx(), cy = rect.cy() - 8 * k;
        double turn = eio(seg(t, 0, beat(4.1)));
        float lon0 = static_cast<float>(-190 + 211 * turn), lat0 = static_cast<float>(8 + 44 * turn);
        float sl = std::sin(lat0 * RAD), cl = std::cos(lat0 * RAD);
        auto put = [&](float lon, float lat, float& x, float& y) {
            float d = (lon - lon0) * RAD, f = lat * RAD;
            x = cx + R * std::cos(f) * std::sin(d);
            y = cy - R * (cl * std::sin(f) - sl * std::cos(f) * std::cos(d));
            return sl * std::sin(f) + cl * std::cos(f) * std::cos(d);
        };
        if (g_shade <= 0) {
            c.fill_ellipse(cx, cy, R, R, Color{0.03f, 0.045f, 0.065f, 0.95f * al});
            c.glow_rrect({cx - R, cy - R, 2 * R, 2 * R}, R, cx - 0.45f * R, cy - 0.5f * R, 1.25f * R, Color{0.42f, 0.56f, 0.72f, 0.42f * al});
            for (int i = 0; i < 7; ++i) c.stroke_ellipse(cx, cy, R + i * 1.7f * k, R + i * 1.7f * k, Color{0.62f, 0.78f, 0.95f, al * 0.30f * std::exp(-i * 0.55f)}, 2 * k);
        }
        c.stroke_ellipse(cx, cy, R, R, ink(0.5f * al), 1.2f);
        for (int g = 0; g < 17; ++g) {
            bool mer = g < 12;
            float px = 0, py = 0, pz = -1;
            for (int i = 0; i <= 36; ++i) {
                float x, y, z = mer ? put(g * 30.0f, -90 + i * 5.0f, x, y) : put(i * 10.0f, (g - 14) * 30.0f, x, y);
                if (i && z > 0 && pz > 0) c.line(px, py, x, y, ink(0.09f * al), 1);
                px = x;
                py = y;
                pz = z;
            }
        }
        float ds = 1.15f * k * std::min(2.6f, R / (178 * k));
        float made = static_cast<float>(seg(t, 60, 1000));
        for (size_t i = 0; i < land_.size() && g_shade <= 0; ++i) {
            if (rnd(static_cast<int>(i)) > made) continue;
            float x, y, z = put(land_[i].lon, land_[i].lat, x, y);
            if (z < 0.03f || (dive > 0 && edge(x, y) <= 0)) continue;
            float lit = std::clamp(0.5f * z - 0.55f * (x - cx) / R + 0.6f * (cy - y) / R + 0.28f, 0.16f, 1.0f);
            c.fill_ellipse(x, y, ds, ds, ink(al * lit * std::min(1.0f, 0.35f + z * 1.6f)));
        }
        float ph = static_cast<float>(t) * 0.0014f + 3.9f, tl = -24 * RAD;
        float ox = 1.5f * R * std::cos(ph), oy = 0.46f * R * std::sin(ph);
        float sx = cx + ox * std::cos(tl) - oy * std::sin(tl), sy = cy + ox * std::sin(tl) + oy * std::cos(tl);
        for (int i = 0; i < 60; ++i) {
            float q = ph - i * 0.075f, q1 = q - 0.045f;
            auto at = [&](float w, float& x, float& y) {
                float ex = 1.5f * R * std::cos(w), ey = 0.46f * R * std::sin(w);
                x = cx + ex * std::cos(tl) - ey * std::sin(tl);
                y = cy + ex * std::sin(tl) + ey * std::cos(tl);
                return std::sin(w) > 0 || std::hypot(x - cx, y - cy) > R;
            };
            float ax, ay, bx, by;
            if (at(q, ax, ay) && at(q1, bx, by)) c.line(ax, ay, bx, by, ink(al * (0.75f - 0.0105f * i)), 1.3f * k);
        }
        float tx, ty, tz = put(14, 48, tx, ty);
        bool front_side = std::sin(ph) > 0 || std::hypot(sx - cx, sy - cy) > R;
        float lock = eo(seg(t, beat(4) - 60, beat(4) + 320));
        if (front_side) {
            if (tz > 0.1f && t > beat(2)) {
                float ba = al * (0.35f + 0.5f * hit);
                for (int i = -1; i <= 1; ++i) c.line(sx, sy, tx + i * 11 * k, ty + i * 4 * k, hot(ba * (i ? 0.5f : 1)), 1.3f * k);
            }
            D2D1_MATRIX_3X2_F old;
            c.rt()->GetTransform(&old);
            c.rt()->SetTransform(D2D1::Matrix3x2F::Rotation(-32, D2D1::Point2F(sx, sy)) * old);
            c.fill_rect({sx - 7 * k, sy - 9 * k, 14 * k, 18 * k}, ink(al));
            c.fill_rect({sx - 1.5f * k, sy + 9 * k, 3 * k, 8 * k}, hot(al));
            for (int s : {-1, 1})
                for (int i = 0; i < 3; ++i)
                    c.fill_rect({sx + s * (11 + i * 10) * k - (s < 0 ? 9 * k : 0), sy - 6 * k, 9 * k, 12 * k}, ink(al * 0.75f));
            c.rt()->SetTransform(old);
        }
        if (tz > 0.1f) {
            for (int i = 0; i < 2; ++i) {
                float p = static_cast<float>(std::fmod(std::max(0.0, t - beat(2)) / (BEAT * 2) + i * 0.5, 1.0));
                if (t > beat(2)) c.stroke_ellipse(tx, ty, 46 * k * p, 46 * k * p, hot(al * (1 - p)), 1.6f * k);
            }
            c.fill_ellipse(tx, ty, 4 * k, 4 * k, hot(al));
            if (lock > 0) {
                float h = (24 + 190 * (1 - lock)) * k;
                paint_brackets(c, {tx - h, ty - h, 2 * h, 2 * h}, ink(al * lock), 0, 15 * k, 3.5f * k);
            }
        }
    }

    struct Path {
        Microsoft::WRL::ComPtr<ID2D1PathGeometry> g;
        Microsoft::WRL::ComPtr<ID2D1GeometrySink> s;
        bool any = false;
        explicit Path(bool winding = true) {
            if (SUCCEEDED(gfx::d2d()->CreatePathGeometry(g.GetAddressOf())) && SUCCEEDED(g->Open(&s)) && winding) s->SetFillMode(D2D1_FILL_MODE_WINDING);
        }
        void add(const P2* p, size_t n) {
            if (!s || n < 3) return;
            static_assert(sizeof(P2) == sizeof(D2D1_POINT_2F));
            s->BeginFigure({p[0].x, p[0].y}, D2D1_FIGURE_BEGIN_FILLED);
            s->AddLines(reinterpret_cast<const D2D1_POINT_2F*>(p + 1), static_cast<UINT32>(n - 1));
            s->EndFigure(D2D1_FIGURE_END_CLOSED);
            any = true;
        }
        void fill(Canvas& c, Color col, Color edge = {0, 0, 0, 0}, float w = 1) {
            if (!s || FAILED(s->Close()) || !any) return;
            c.rt()->FillGeometry(g.Get(), c.brush(col));
            if (edge.a > 0) c.rt()->DrawGeometry(g.Get(), c.brush(edge), w);
        }
    };

    void city(Canvas& c, double t, const Cam& m, float k, float al, float hit) {
        if (g_shade > 0) {
            town(c, t, m, k, al, hit, 1);
            return;
        }
        Microsoft::WRL::ComPtr<ID2D1GradientStopCollection> gs;
        Microsoft::WRL::ComPtr<ID2D1RadialGradientBrush> mask;
        const D2D1_GRADIENT_STOP st[] = {{0, {0, 0, 0, 1}}, {0.56f, {0, 0, 0, 1}}, {0.72f, {0, 0, 0, 0.72f}}, {0.87f, {0, 0, 0, 0.22f}}, {1, {0, 0, 0, 0}}};
        if (SUCCEEDED(c.rt()->CreateGradientStopCollection(st, 5, &gs)) &&
            SUCCEEDED(c.rt()->CreateRadialGradientBrush(D2D1::RadialGradientBrushProperties({rect.cx(), rect.cy()}, {0, 0}, rect.w * 0.45f, rect.h * 0.47f), gs.Get(), &mask))) {
            c.rt()->PushLayer(D2D1::LayerParameters(rect.d2d(), nullptr, D2D1_ANTIALIAS_MODE_PER_PRIMITIVE, D2D1::IdentityMatrix(), al * (1 - 0.6f * static_cast<float>(eio(seg(t, QUIET - 300, QUIET + 500)))), mask.Get()), nullptr);
            town(c, t, m, k, 1, hit, 0);
            c.rt()->PopLayer();
        }
        town(c, t, m, k, al, hit, 1);
    }

    template <class Put>
    void ground(Canvas& c, double t, const Cam& m, float z, double reach, float low, Put&& put, float k) {
        const Town& map = town_map();
        const float ca = std::cos(static_cast<float>(m.rot) * RAD), sa = std::sin(static_cast<float>(m.rot) * RAD);
        const float mx = static_cast<float>(m.x), my = static_cast<float>(m.y), R = static_cast<float>(reach);
        const float tilt = 54 * RAD * low, limit = std::min(R, 0.72f * 1050 * k / std::max(0.05f, std::sin(tilt)) / z);
        auto near_us = [&](P2 p) { return (p.x - mx) * sa + (p.y - my) * ca; };
        std::vector<P2> in, out;
        auto flat = [&](const std::vector<P2>& p, Path& to) {
            in.clear();
            for (size_t i = 0, j = p.size() - 1; i < p.size(); j = i++) {
                float a = limit - near_us(p[j]), b = limit - near_us(p[i]);
                if ((a >= 0) != (b >= 0)) {
                    float u = a / (a - b);
                    in.push_back({p[j].x + (p[i].x - p[j].x) * u, p[j].y + (p[i].y - p[j].y) * u});
                }
                if (b >= 0) in.push_back(p[i]);
            }
            out.clear();
            for (auto& q : in) {
                P2 o;
                if (put(q.x, q.y, 0, o)) out.push_back(o);
            }
            to.add(out.data(), out.size());
        };
        auto seen = [&](const Town::Shape& s) { return std::hypot(s.x - mx, s.y - my) < R + s.far_out; };

        {
            Path park(false), water(false);
            for (auto& a : map.areas)
                if (seen(a)) flat(a.p, a.kind ? park : water);
            park.fill(c, Color{0.17f, 0.21f, 0.18f, 0.80f});
            water.fill(c, Color{0.13f, 0.21f, 0.29f, 1}, Color{0.50f, 0.60f, 0.70f, 0.9f}, 1.2f);
        }
        static constexpr float WIDE[3] = {0.27f, 0.18f, 0.115f}, LEAST[3] = {2.0f, 1.5f, 1.1f};
        const int classes = z < 9 * k ? 1 : z < 30 * k ? 2 : 3;
        for (int pass = 0; pass < 2; ++pass)
            for (int kind = classes - 1; kind >= 0; --kind) {
                if (!pass && kind && z < 45 * k) continue;
                Path path;
                const float half = std::max(WIDE[kind], LEAST[kind] / z) / 2 + (pass ? 0 : 1.1f / z);
                for (auto& s : map.roads) {
                    if (s.kind != kind || !seen(s)) continue;
                    for (size_t i = 1; i < s.p.size(); ++i) {
                        P2 a = s.p[i - 1], b = s.p[i];
                        float dx = b.x - a.x, dy = b.y - a.y, l = std::hypot(dx, dy);
                        float mid = std::hypot((a.x + b.x) / 2 - mx, (a.y + b.y) / 2 - my);
                        if (l < 1e-4f || mid > R + l / 2) continue;
                        dx *= half / l, dy *= half / l;
                        P2 pa, pb;
                        if (near_us(a) > limit || near_us(b) > limit || !put(a.x, a.y, 0, pa) || !put(b.x, b.y, 0, pb)) continue;
                        if (std::max(pa.x, pb.x) < rect.x || std::min(pa.x, pb.x) > rect.r() || std::max(pa.y, pb.y) < rect.y || std::min(pa.y, pb.y) > rect.b()) continue;
                        P2 o[10];
                        int n = 0;
                        bool ok = true;
                        auto to = [&](P2 e, float along, float side) { ok = ok && put(e.x + dx * along - dy * side, e.y + dy * along + dx * side, 0, o[n++]); };
                        const bool big = half * z > 2.5f;
                        to(a, 0, 1), to(b, 0, 1);
                        if (big) to(b, 0.7f, 0.7f);
                        to(b, big ? 1.0f : 0.7f, 0);
                        if (big) to(b, 0.7f, -0.7f);
                        to(b, 0, -1), to(a, 0, -1);
                        if (big) to(a, -0.7f, -0.7f);
                        to(a, big ? -1.0f : -0.7f, 0);
                        if (big) to(a, -0.7f, 0.7f);
                        if (ok) path.add(o, static_cast<size_t>(n));
                    }
                }
                path.fill(c, pass ? Color{0.10f, 0.105f, 0.115f, 1} : kind == 0 ? Color{0.58f, 0.59f, 0.61f, 1} : Color{0.34f, 0.35f, 0.37f, 1});
            }
        if (z > 30 * k)
            for (size_t i = 0; i < map.roads.size(); ++i) {
                auto& s = map.roads[i];
                if (s.kind > 1 || s.len < 3 || !seen(s)) continue;
                const float gap = 7;
                float run = static_cast<float>(std::fmod(t * 0.0011 * (0.8 + 0.5 * rnd(static_cast<int>(i))) + rnd(static_cast<int>(i) + 7) * gap, gap)), gone = 0;
                for (size_t q = 1; q < s.p.size(); ++q) {
                    P2 a = s.p[q - 1], b = s.p[q], o;
                    float l = std::hypot(b.x - a.x, b.y - a.y);
                    for (; run < gone + l; run += gap) {
                        float u = (run - gone) / l, x = a.x + (b.x - a.x) * u, y = a.y + (b.y - a.y) * u;
                        if (std::hypot(x - mx, y - my) > R || !put(x, y, 0.03, o)) continue;
                        float w = std::max(1.1f, z * 0.016f);
                        c.fill_ellipse(o.x, o.y, w, w, i % 2 ? hot(0.95f) : Color{1, 0.95f, 0.82f, 0.95f});
                    }
                    gone += l;
                }
            }

        const float grow = std::min(1.0f, std::max(0.0f, low - 0.30f) * 1.9f), least = (z < 60 * k ? 70 : 40) * k * k / (z * z);
        auto target = [&](int id) {
            for (int q : map.target)
                if (q == id) return true;
            return false;
        };
        struct House {
            float d;
            int id;
        };
        std::vector<House> hs;
        for (size_t i = 0; i < map.houses.size(); ++i) {
            auto& h = map.houses[i];
            if (h.size < least || std::hypot(h.x - mx, h.y - my) > R + h.far_out) continue;
            P2 o;
            float d;
            if (near_us({h.x, h.y}) > limit - h.far_out || !put(h.x, h.y, 0, o, &d)) continue;
            const float w = h.far_out * z * 1.3f, ox = (o.x - rect.cx()) / (rect.w * 0.45f + w), oy = (o.y - h.up * grow * z * 0.4f - rect.cy()) / (rect.h * 0.46f + w + h.up * grow * z * 0.4f);
            if (ox * ox + oy * oy > 1) continue;
            hs.push_back({d, static_cast<int>(i)});
        }
        if (z < 15 * k) return;
        if (grow <= 0) {
            Path roofs, marks;
            for (auto& h : hs) flat(map.houses[h.id].p, target(h.id) ? marks : roofs);
            float a = static_cast<float>(seg(z, 15 * k, 22 * k));
            roofs.fill(c, Color{0.46f, 0.47f, 0.49f, a});
            marks.fill(c, hot(a));
            return;
        }
        std::sort(hs.begin(), hs.end(), [](const House& a, const House& b) { return a.d < b.d; });
        {
            Path sh;
            for (auto& q : hs) {
                auto& h = map.houses[q.id];
                const float sx = h.up * grow * 0.55f, sy = h.up * grow * 0.32f;
                if (z < 62 * k) {
                    out.clear();
                    bool ok = true;
                    for (auto& p : h.p) {
                        P2 o;
                        ok = ok && put(p.x + sx * 0.8f, p.y + sy * 0.8f, 0, o);
                        out.push_back(o);
                    }
                    if (ok) sh.add(out.data(), out.size());
                    continue;
                }
                for (size_t i = 0, j = h.p.size() - 1; i < h.p.size(); j = i++) {
                    P2 a = h.p[j], b = h.p[i];
                    if ((b.x - a.x) * sy - (b.y - a.y) * sx >= 0) continue;
                    const P2 w[4] = {a, b, {b.x + sx, b.y + sy}, {a.x + sx, a.y + sy}};
                    P2 o[4];
                    bool ok = true;
                    for (int n = 0; n < 4 && ok; ++n) ok = put(w[n].x, w[n].y, 0, o[n]);
                    if (ok) sh.add(o, 4);
                }
            }
            sh.fill(c, Color{0, 0, 0, 0.32f});
        }
        std::vector<P2> g, u;
        std::optional<Path> far_wall[2], far_roof;
        int held = 0;
        auto flush = [&] {
            static constexpr float FAR_LIT[2] = {0.19f, 0.34f};
            for (int e = 0; e < 2; ++e)
                if (far_wall[e]) far_wall[e]->fill(c, Color{FAR_LIT[e] * 0.97f, FAR_LIT[e], FAR_LIT[e] * 1.05f, 1});
            if (far_roof) far_roof->fill(c, Color{0.4365f, 0.45f, 0.4725f, 1});
            far_wall[0].reset(), far_wall[1].reset(), far_roof.reset();
            held = 0;
        };
        for (auto& q : hs) {
            auto& h = map.houses[q.id];
            const size_t n = h.p.size();
            const float up = h.up * grow;
            g.resize(n);
            u.resize(n);
            bool ok = true;
            for (size_t i = 0; i < n && ok; ++i) ok = put(h.p[i].x, h.p[i].y, 0, g[i]) && put(h.p[i].x, h.p[i].y, up, u[i]);
            if (!ok) continue;
            const bool mark = target(q.id);
            const float tone = 1 + (0.28f * rnd(q.id) - 0.14f) * static_cast<float>(seg(z, 62 * k, 80 * k));
            auto shade_of = [&](float v) { return mark ? Color{v * 1.9f, v * 0.5f, v * 0.52f, 1} : Color{v * tone * 0.97f, v * tone, v * tone * 1.05f, 1}; };
            const bool fine = mark || z > 62 * k;
            if (mark) flush();
            std::optional<Path> wall[4], rows;
            const bool windows = up * z > 26 * k && z > 60 * k;
            for (size_t j = n - 1, i = 0; i < n; j = i++) {
                const P2 w[4] = {g[j], g[i], u[i], u[j]};
                float a = 0;
                for (int e = 0, f = 3; e < 4; f = e++) a += w[f].x * w[e].y - w[e].x * w[f].y;
                if (a <= 0) continue;
                float nx = h.p[i].y - h.p[j].y, ny = h.p[j].x - h.p[i].x, l = std::hypot(nx, ny);
                float lit = l > 0 ? 0.5f - 0.5f * (0.87f * nx + 0.5f * ny) / l : 0;
if (!fine) {
                    auto& side = far_wall[lit > 0.5f];
                    if (!side) side.emplace();
                    side->add(w, 4);
                    continue;
                }
                auto& side = wall[fine ? std::clamp(static_cast<int>(lit * 4), 0, 3) : lit > 0.5f ? 3 : 1];
                if (!side) side.emplace();
                side->add(w, 4);
                if (windows && std::hypot(g[i].x - g[j].x, g[i].y - g[j].y) > 9 * k) {
                    const int floors = std::min(14, static_cast<int>(up / 0.085f));
                    for (int e = 1; e < floors; ++e) {
                        float v = (e - 0.16f) / floors, v2 = (e + 0.16f) / floors;
                        auto at = [&](size_t s, float p) { return P2{g[s].x + (u[s].x - g[s].x) * p, g[s].y + (u[s].y - g[s].y) * p}; };
                        const P2 b[4] = {at(j, v), at(i, v), at(i, v2), at(j, v2)};
                        if (!rows) rows.emplace();
                        rows->add(b, 4);
                    }
                }
            }
            if (!fine) {
                if (!far_roof) far_roof.emplace();
                far_roof->add(u.data(), n);
                if (++held >= 40) flush();
                continue;
            }
            static constexpr float LIT[4] = {0.13f, 0.19f, 0.26f, 0.34f};
            for (int e = 0; e < 4; ++e)
                if (wall[e]) wall[e]->fill(c, shade_of(LIT[e]));
            if (rows) rows->fill(c, Color{0, 0, 0, 0.20f});
            Path roof;
            roof.add(u.data(), n);
            roof.fill(c, shade_of(0.45f), Color{1, 1, 1, h.far_out * z > 16 * k ? 0.16f : 0.0f}, 1);
        }
        flush();
    }

    void town(Canvas& c, double t, const Cam& m, float k, float al, float hit, int part_no) {
        const float z = static_cast<float>(std::exp(m.z));
        float fx, fy;
        aim(m, k, fx, fy);
        const float ca = std::cos(static_cast<float>(m.rot) * RAD), sa = std::sin(static_cast<float>(m.rot) * RAD);
        const float low = static_cast<float>(eio(seg(m.z, std::log(26.0 * k), std::log(92.0 * k))));
        const float tilt = 54 * RAD * low, ct = std::cos(tilt), st = std::sin(tilt), far_d = 1050 * k;
        auto put = [&](double wx, double wy, double up, P2& o, float* depth = nullptr) {
            float dx = static_cast<float>(wx - m.x) * z, dy = static_cast<float>(wy - m.y) * z, h = static_cast<float>(up) * z;
            float X = dx * ca - dy * sa, Y = dx * sa + dy * ca, d = Y * st + h * ct;
            if (depth) *depth = d;
            if (d > far_d * 0.8f) return false;
            float s = far_d / (far_d - d);
            o = {fx + X * s, fy + (Y * ct - h * st) * s};
            return true;
        };
        const float see = (800 + 420 * low) * k;
        auto fade = [&](double wx, double wy, const P2& o) {
            if (part_no) return al * edge(o.x, o.y, 90);
            float d = static_cast<float>(std::hypot(wx - m.x, wy - m.y)) * z / see, far_out = 170 * k;
            bool near_window = o.x > rect.x - far_out && o.x < rect.r() + far_out && o.y > rect.y - far_out && o.y < rect.b() + far_out * 2;
            return d < 1 && near_window ? 1.0f : 0.0f;
        };
        const double reach = std::min(170.0, static_cast<double>(see / z));
        const bool paint = part_no == 0;

        if (paint) ground(c, t, m, z, reach, low, put, k);
        if (part_no == 0) return;
        al *= static_cast<float>(1 - seg(t, QUIET - 500, QUIET));
        if (al <= 0.01f) return;
        for (int i = 0; i < PARTS; ++i) {
            double b = beat(STOPS[i].n);
            P2 o;
            const auto& hs = town_map().houses;
            const size_t id = static_cast<size_t>(town_map().target[i]);
            if (!put(STOPS[i].x, STOPS[i].y, id < hs.size() ? hs[id].up * std::min(1.0f, std::max(0.0f, low - 0.30f) * 1.9f) : 0, o)) continue;
            float e = edge(o.x, o.y, 50) * al, on = eo(seg(t, b - 90, b + 420));
            if (e <= 0.01f) continue;
            c.fill_ellipse(o.x, o.y, 4 * k, 4 * k, ink(e));
            if (on <= 0) continue;
            if (t < beat(STOPS[i + 1].n) - LEG_IN) {
                float rr = (34 + 110 * (1 - on) + 2 * hit) * k;
                c.stroke_ellipse(o.x, o.y, rr, rr, ink(e * on * 0.9f), 1.6f * k);
            } else {
                c.stroke_ellipse(o.x, o.y, 9 * k, 9 * k, ink(e * 0.9f), 1.5f * k);
            }
        }
        for (double h : {BURST}) {
            float p = static_cast<float>(seg(t, h, h + 1100));
            if (p <= 0 || p >= 1) continue;
            float rr = rect.w * 0.6f * eo(p);
            for (int q = 0; q < 120; ++q) {
                float a0 = q * 3 * RAD, a1 = a0 + 3 * RAD, x0 = rect.cx() + rr * std::cos(a0), y0 = rect.cy() + rr * std::sin(a0);
                float e = edge(x0, y0, 60);
                if (e > 0) c.line(x0, y0, rect.cx() + rr * std::cos(a1), rect.cy() + rr * std::sin(a1), ink(e * 0.5f * (1 - p)), 1.6f * k);
            }
        }
    }

    void terminal_view(Canvas& c, double T, float cx, float cy) {
        if (g_shade > 0 || T < 20) return;
        const double go = LEAD + BEAT0 - 150;
        float in = eo(seg(T, 20, 190)), out = static_cast<float>(seg(T, go, go + 340));
        if (out >= 1) return;
        const float z = 0.88f * std::min({1.15f, rect.w / 993, rect.h / 519});
        c.push_layer(rect, 0, in * (1 - out));
        {
            Move m(c, 0, 0, (0.95f + 0.05f * in) * (1 + 2.4f * out * out * out), cx, cy);
            const float w = std::round(993 * z), h = std::round(519 * z), bar = std::round(31 * z), sb = std::round(17 * z);
            RectF win{std::round(cx - w / 2), std::round(cy - h / 2), w, h};
            for (int i = 1; i <= 14; ++i) {
                float d = i * i * 0.10f;
                D2D1_ROUNDED_RECT rr{D2D1::RectF(win.x - d, win.y - d + 5, win.r() + d, win.b() + d + 5), d, d};
                c.rt()->FillRoundedRectangle(rr, c.brush(Color{0, 0, 0, 0.026f}));
            }
            const Color dark{0, 0, 0, 1}, gray{0.8f, 0.8f, 0.8f, 1}, thumb{0.804f, 0.804f, 0.804f, 1}, arrow{0.376f, 0.376f, 0.376f, 1};
            c.fill_rect(win, Color{0.047f, 0.047f, 0.047f, 1});
            c.fill_rect({win.x, win.y, w, bar}, Color{1, 1, 1, 1});
            const float ic = std::round(16 * z);
            RectF ir{win.x + std::round(8 * z), win.y + std::round((bar - ic) / 2), ic, ic};
            if (cmd_icon_) c.image(*cmd_icon_, ir);
            gfx::Font ui;
            ui.size = 12 * z;
            c.text("Command Prompt", ui, {ir.r() + 6 * z, win.y, 300 * z, bar}, dark, HAlign::Left, VAlign::Middle);
            gfx::Font sym{gfx::icon_family(), 10 * z, 400};
            const char* btn[] = {"\xEE\xA4\xA1", "\xEE\xA4\xA2", "\xEE\xA2\xBB"};
            for (int i = 0; i < 3; ++i) c.text(btn[i], sym, {win.r() - 46 * z * (3 - i), win.y, 46 * z, bar}, dark, HAlign::Center, VAlign::Middle);
            RectF sr{win.r() - sb, win.y + bar, sb, h - bar};
            c.fill_rect(sr, Color{0.941f, 0.941f, 0.941f, 1});
            for (int up : {0, 1}) {
                float ay = up ? sr.y + sb / 2 : sr.b() - sb / 2, ax = sr.cx(), q = 3.5f * z, d = up ? -1.0f : 1.0f;
                c.line(ax - q, ay - d * q / 2, ax, ay + d * q / 2, arrow, 1.6f * z);
                c.line(ax + q, ay - d * q / 2, ax, ay + d * q / 2, arrow, 1.6f * z);
            }

            gfx::Font f;
            f.family = L"Consolas";
            f.size = 14.6f * z;
            const float cw = gfx::measure("0000000000", f).w / 10, lh = 16 * z;
            auto& ls = terminal();
            size_t last = 0;
            for (size_t i = 0; i < ls.size(); ++i)
                if (T >= ls[i].at - (ls[i].prompt ? 190 : 0)) last = i;
            const size_t rows = 30, used = last + (ls[last].prompt ? 1 : 2), top = used > rows ? used - rows : 0;
            c.fill_rect({sr.x, sr.y + sb + (sr.h - 2 * sb - 18 * z) * static_cast<float>(top) / 2400, sb, 18 * z}, thumb);
            float x = win.x + 1, y = win.y + bar + std::round((h - bar - rows * lh) / 2);
            c.push_clip({win.x, win.y + bar, w - sb, h - bar});
            for (size_t i = top; i <= last; ++i, y += lh) {
                auto& l = ls[i];
                std::string t = l.s;
                bool typing = false;
                if (l.prompt) {
                    t = l.prompt;
                    for (size_t n = 0; n < l.s.size() && l.key(n) <= T; ++n) {
                        typing = T - l.key(n) < 420;
                        if (l.s[n] == '\b') t.pop_back();
                        else t += l.s[n];
                    }
                }
                if (!t.empty()) c.text(t, f, {x, y, w, lh}, gray, HAlign::Left, VAlign::Middle);
                if (i == last && (typing || std::fmod(T, 1060) < 530))
                    c.fill_rect({x + (l.prompt ? static_cast<float>(t.size()) * cw : 0), y + lh - 3 * z + (l.prompt ? 0 : lh), cw, 2 * z}, gray);
            }
            c.pop_clip();
            c.stroke_rrect(win, 0, Color{0.42f, 0.42f, 0.42f, 1}, 1);
        }
        c.pop_layer();
    }

    void front(Canvas& c, double t) {
        const float k = scale(), hit = kick(t), cx = rect.cx(), cy = rect.cy();
        if (t < 420) terminal_view(c, t + LEAD, cx, cy);
        if (t < beat(6)) {
            float a = static_cast<float>(1 - seg(t, beat(6) - 420, beat(6) - 200));
            if (a > 0) {
                typed(c, t < beat(4) ? "Connecting to satellite" : "Target locked", t, t < beat(4) ? 260 : beat(4), cond(19 * k, 700, 0.35f), cx, cy + 232 * k,
                      t < beat(4) ? ink(a) : hot(a));
            }
        }
        for (int i = 0; i < PARTS; ++i) {
            double b = beat(STOPS[i].n), e = beat(STOPS[i + 1].n) - LEG_IN;
            if (t > b - 170 && t < e + 230) part(c, i, t, b, e, cx, cy, k, hit);
        }
        if (t > QUIET - 100) title(c, t, cx, cy, k, hit);
        hud(c, t, k, hit);
    }

    static void typed(Canvas& c, const std::string& s, double t, double at, const gfx::Font& f, float cx, float y, Color col) {
        size_t n = static_cast<size_t>(std::clamp((t - at) / 24.0, 0.0, static_cast<double>(s.size())));
        if (!n) return;
        float w = gfx::measure(s, f).w;
        c.text(s.substr(0, n), f, {cx - w / 2, y, w + 40, f.size * 1.5f}, col, HAlign::Left, VAlign::Middle);
        if (n < s.size()) c.fill_rect({cx - w / 2 + gfx::measure(s.substr(0, n), f).w + 3, y + f.size * 0.25f, f.size * 0.5f, f.size}, col);
    }

    void headline(Canvas& c, const std::string& s, const gfx::Font& f, float x, float y, float h, double a, float q, float k) {
        x -= 40 * k * q * q;
        c.push_clip({rect.x, y, rect.w, h * 1.04f});
        for (size_t i = 0; i < s.size(); ++i) {
            std::string ch = s.substr(i, 1);
            double at = static_cast<double>(i) * 30 - 80;
            float lw = ch == " " ? f.size * 0.3f : gfx::measure(ch, f).w, p = eo(seg(a, at, at + 340));
            c.text(ch, f, {x - 30, y + h * 0.7f * (1 - p), lw + 60, h}, ink(p * (1 - q)), HAlign::Center, VAlign::Middle);
            x += lw;
        }
        c.pop_clip();
    }

    void part(Canvas& c, int i, double t, double b, double e, float cx, float cy, float k, float hit) {
        const Part& p = parts_[i];
        const double a = t - b;
        const float in = eo(seg(a, -110, 330)), out = static_cast<float>(seg(t, e, e + 210)), on = in * (1 - out);
        const float L = cx - 410 * k;
        RectF ic{L + 5 * k, cy + 56 * k, 26 * k, 26 * k};
        if (on > 0.01f && g_shade <= 0) {
            c.push_layer(ic.inset(-4, -4, -4, -4), 0, on);
            if (p.info.shape) p.info.shape(c, ic, INK);
            else if (p.info.img) c.image(*p.info.img, ic);
            else if (p.info.glyph) c.text(p.info.glyph, {gfx::icon_family(), 24 * k, 400}, ic, INK, HAlign::Center, VAlign::Middle);
            c.pop_layer();
        }
        gfx::Font big = head(70 * k);
        float tw = gfx::measure(p.title, big).w, room = 500 * k;
        if (tw > room) big = head(70 * k * room / tw);
        headline(c, p.title, big, L, cy + 84 * k, 92 * k, a * 0.62, out, k);
        c.fill_rect({L + 5 * k, cy + 184 * k, 64 * k * eo(seg(a, 0, 700)) * (1 - out), 3 * k}, hot(1));
        c.text(p.sub, cond(20 * k, 700, 0.1f), {L + 5 * k + 30 * k * (1 - in), cy + 196 * k, 480 * k, 28 * k}, ink(on), HAlign::Left, VAlign::Middle);

        const float q = 0.70f * k, fx = cx - 195 * k + 44 * k, fy = cy - 92 * k;
        RectF full{cx + 130 * k, fy - 98 * q, 290 * q, 196 * q};
        const float ly = eo(seg(a, 40, 420)) * (1 - out);
        c.line(fx, fy, fx + (full.x - fx) * ly, fy, ink(0.7f * ly), 1.3f * k);
        const float h = full.h * eo(seg(a, 160, 620)) * (1 - eo(out));
        if (h < 1) return;
        RectF r{full.x, full.cy() - h / 2, full.w, h};
        c.fill_rect(r, tone(PANE, 0.94f));
        c.stroke_rrect(r, 0, ink(0.22f), 1);
        if (g_shade > 0) return;
        c.push_clip(r);
        show(c, i, (a - 160) * (i ? 0.6 : 0.5), full.inset(16 * q, 16 * q, 16 * q, 16 * q), q, hit);
        c.pop_clip();
    }

    static void show(Canvas& c, int i, double a, RectF r, float k, float hit) {
        int step = static_cast<int>(std::max(0.0, a) / BEAT);
        switch (i) {
        case 0:
            for (int n = 0; n < 4; ++n) {
                bool on = n == step % 4;
                float w = r.w * (0.55f + 0.4f * rnd(n + 3)) * eo(seg(a, -60 + n * 45, 260 + n * 45));
                c.fill_rect({r.x, r.y + n * 22 * k, w, 9 * k}, ink(on ? 0.95f : 0.2f));
                if (on) c.fill_rect({r.x - 9 * k, r.y + n * 22 * k - 2 * k, 3 * k, 13 * k}, hot(1));
            }
            for (int n = 0; n < 24; ++n) {
                float h = (8 + 46 * rnd(n + step * 31) * (0.35f + 0.65f * hit)) * k, bw = r.w / 24;
                c.fill_rect({r.x + n * bw, r.b() - h, bw - 3 * k, h}, n % 6 == 2 ? hot(0.9f) : ink(0.5f));
            }
            break;
        case 1: {
            float p = eo(seg(a, -40, 820));
            c.text(commas(static_cast<int>(128400 * p)), cond(50 * k, 600, 0.02f), {r.x, r.y - 8 * k, r.w + 20, 62 * k}, INK, HAlign::Left, VAlign::Middle);
            c.text("messages", cond(15 * k, 400, 0.2f), {r.x + 2, r.y + 52 * k, r.w, 20 * k}, ink(0.5f), HAlign::Left, VAlign::Middle);
            for (int n = 0; n < 12; ++n) {
                float bw = r.w / 12, h = (14 + 58 * rnd(n + 40)) * k * eo(seg(a, n * 34, 320 + n * 34));
                c.fill_rect({r.x + n * bw, r.b() - h, bw - 4 * k, h}, n == 7 ? hot(1) : ink(0.35f));
            }
            break;
        }
        case 2: {
            const char* nm[] = {"Robux", "Games", "Badges", "Friends"};
            const int val[] = {8450, 212, 133, 96};
            for (int n = 0; n < 4; ++n) {
                float p = eo(seg(a, n * 90 - 40, 260 + n * 90)), w = (r.w - 10 * k) / 2, h = (r.h - 10 * k) / 2;
                RectF q{r.x + (n % 2) * (w + 10 * k), r.y + (n / 2) * (h + 10 * k) + 24 * k * (1 - p), w, h};
                c.fill_rect(q, ink(0.06f * p));
                c.text(commas(static_cast<int>(val[n] * p)), cond(32 * k, 600, 0.02f), {q.x + 10 * k, q.y + 5 * k, w, 38 * k}, ink(p), HAlign::Left, VAlign::Middle);
                c.text(nm[n], cond(13 * k, 400, 0.15f), {q.x + 11 * k, q.y + 43 * k, w, 18 * k}, ink(0.5f * p), HAlign::Left, VAlign::Middle);
            }
            break;
        }
        case 3:
            for (int n = 0; n < 3; ++n) {
                float h = (r.h - 16 * k) / 3, p = eo(seg(a, n * 60 - 60, 240 + n * 60)), d = eo(seg(a, (n + 0.6) * BEAT * 0.8, (n + 0.6) * BEAT * 0.8 + 140));
                RectF q{r.x + 40 * k * (1 - p), r.y + n * (h + 8 * k), r.w, h};
                c.fill_rect(q, ink(0.06f * p));
                c.fill_rect({q.x + 8 * k, q.y + 8 * k, h * 1.3f, h - 16 * k}, ink(0.2f * p));
                c.fill_rect({q.x + h * 1.3f + 20 * k, q.cy() - 4 * k, 60 * k, 8 * k}, ink(0.3f * p));
                if (d > 0) {
                    float z = 1 + 0.7f * (1 - d);
                    Move m(c, 0, 0, z, q.r() - 44 * k, q.cy());
                    RectF b{q.r() - 84 * k, q.cy() - 12 * k, 76 * k, 24 * k};
                    c.fill_rect(b, ink(0.95f * d));
                    c.text("Claimed", cond(14 * k, 700, 0.08f), b, BLACK.with_alpha(d), HAlign::Center, VAlign::Middle);
                }
            }
            break;
        case 4: {
            int day = 121 + static_cast<int>(7 * eo(seg(a, 0, 560)));
            c.text("Day " + std::to_string(day), cond(48 * k, 600, 0.02f), {r.x, r.y, r.w + 20, 66 * k}, INK, HAlign::Left, VAlign::Middle);
            for (int n = 0; n < 7; ++n) {
                float w = r.w / 7, p = eo(seg(a, n * 70, 160 + n * 70));
                RectF q{r.x + n * w, r.b() - 46 * k, w - 6 * k, w - 6 * k};
                c.fill_rect(q, ink(0.1f));
                float s = q.w * p;
                c.fill_rect({q.cx() - s / 2, q.cy() - s / 2, s, s}, n == 6 ? hot(p) : ink(0.85f * p));
            }
            break;
        }
        default:
            for (int n = 0; n < 12; ++n) {
                float w = (r.w - 18 * k) / 4, h = (r.h - 12 * k) / 3, p = eo(seg(a, ((n * 5) % 12) * 34 - 60, 190 + ((n * 5) % 12) * 34));
                RectF q{r.x + (n % 4) * (w + 6 * k), r.y + (n / 4) * (h + 6 * k), w, h};
                float s = 1.5f - 0.5f * p;
                RectF z{q.cx() - w * s / 2, q.cy() - h * s / 2, w * s, h * s};
                c.fill_rect(z, n == 6 ? hot(0.85f * p) : ink((0.14f + 0.3f * rnd(n + 60)) * p));
                c.fill_ellipse(z.x + z.w * 0.28f, z.y + z.h * 0.3f, 4 * k, 4 * k, ink(0.6f * p));
                c.fill_rect({z.x, z.b() - z.h * 0.3f, z.w, z.h * 0.3f}, Color{0, 0, 0, 0.22f * p});
            }
        }
    }

    void title(Canvas& c, double t, float cx, float cy, float k, float hit) {
        float in = eo(seg(t, QUIET - 100, QUIET + 500));
        float s = 108 * k, my = cy - 112 * k;
        paint_y(c, cx, my, s * 1.05f, ink(in));
        headline(c, "Yoizentra", head(90 * k, 0), cx - gfx::measure("Yoizentra", head(90 * k, 0)).w / 2, cy - 40 * k, 124 * k, (t - QUIET - 120) * 0.55, 0, k);
        typed(c, "Everything in one place", t, QUIET + 1350, cond(19 * k, 400, 0.28f), cx, cy + 82 * k, ink(0.9f));

        double p = seg(t, QUIET + 250, DROP - 60);
        float bw = 260 * k, bx = cx - bw / 2, by = cy + 134 * k;
        float show = eo(seg(t, QUIET + 150, QUIET + 500));
        c.fill_rect({bx, by + 3 * k, bw * show, 2 * k}, ink(0.28f * show));
        c.fill_rect({bx, by + 3 * k, bw * static_cast<float>(p), 2 * k}, ink(0.95f));
    }

    void hud(Canvas& c, double t, float k, float hit) {
        float a = eo(seg(t, 150, 500));
        RectF r = rect.inset(rect.w * 0.07f, rect.h * 0.07f, rect.w * 0.07f, rect.h * 0.07f);
        gfx::Font f = cond(std::max(11.0f, 13 * k), 600, 0.16f);
        float credit = static_cast<float>(seg(t, beat(6) - 100, beat(6) + 300) * (1 - seg(t, DROP - 300, DROP)));
        if (credit > 0) c.text("\xC2\xA9 OpenStreetMap contributors", cond(std::max(10.0f, 11 * k), 400), {r.r() - 338, r.b() - 52, 320, 18}, ink(0.65f * credit), HAlign::Right, VAlign::Middle);
        if (can_skip_) c.text("Click or press any key to skip", f, {r.r() - 338, r.b() - 32, 320, 20}, ink(0.75f * a), HAlign::Right, VAlign::Middle);
        for (int i = 0; i < PARTS; ++i) {
            double at = beat(STOPS[i].n), end = beat(STOPS[i + 1].n);
            float p = static_cast<float>(seg(t, at, end));
            RectF q{r.x + 18 + i * 30.0f, r.b() - 22, 24, 3};
            c.fill_rect(q, ink(0.35f * a));
            c.fill_rect({q.x, q.y, q.w * p, 3}, t < end && p > 0 ? hot(a) : ink(0.8f * a));
        }
    }

    App& app_;
    std::vector<Part> parts_;
    std::vector<LonLat> land_;
    double t0_ = 0;
    double hold_ = -1, from_ = 0;
    static constexpr double NOT = -1e9;
    double skip_at_ = NOT;
    bool skipped() const { return skip_at_ > NOT; }
    bool done_ = false, can_skip_ = true;
    UINT_PTR timer_ = 0;
    const bool timing_ = std::getenv("YOIZENTRA_SOUND_CHECK") != nullptr;
    double last_paint_ = 0;
    std::vector<double> gaps_;
    gfx::Image::Ptr cmd_icon_;
    IntroSound* sound_ = nullptr;
    bool sound_on_ = true;

public:
    void attach_sound(IntroSound* s) { sound_ = s; }

    static void fade_sound(App* a, int gen, double since) {
        a->after(40, [a, gen, since] {
            if (gen != g_sound_gen || !g_sound) return;
            double p = seg(mono() - since, 1.3, 4.2);
            g_sound->volume(static_cast<float>((1 - p) * (1 - p)));
            if (p >= 1 || g_sound->done()) g_sound.reset();
            else fade_sound(a, gen, since);
        });
    }

private:
    double now_ms() const { return (mono() - t0_) * 1000.0 - LEAD; }
    double out_start() const { return skipped() ? skip_at_ : DROP; }
    double out_len() const { return skipped() ? SKIP_MS : EXIT_MS; }

    void skip() {
        if (!can_skip_ || hold_ >= 0 || skipped()) return;
        double t = now_ms();
        if (t >= DROP) return;
        skip_at_ = t;
    }

    void frame() {
        double asked = mono();
        timer_ = app_.after(15, [this, asked] {
            timer_ = 0;
            if (done_) return;
            bool shown = IsWindowVisible(app_.hwnd()) && !IsIconic(app_.hwnd());
            if (!shown) t0_ += mono() - asked;
            if (sound_ && sound_ == g_sound.get() && shown != sound_on_) {
                sound_on_ = shown;
                sound_->pause(!shown);
            }
            double t = hold_ >= 0 ? hold_ - LEAD : now_ms();
            app_.reveal_ = static_cast<float>(seg(t, out_start(), out_start() + out_len()));
            if (skipped() && sound_ && sound_ == g_sound.get())
                sound_->volume(1 - static_cast<float>(seg(t, skip_at_, skip_at_ + SKIP_MS * 0.8)));
            if (hold_ < 0 && t >= out_start() + out_len()) {
                done_ = true;
                if (timing_ && !gaps_.empty()) {
                    std::sort(gaps_.begin(), gaps_.end());
                    char b[120];
                    std::snprintf(b, sizeof b, "intro frames: %zu, middle %.1f ms, 95%% %.1f ms, worst %.1f ms", gaps_.size(), gaps_[gaps_.size() / 2],
                                  gaps_[gaps_.size() * 95 / 100], gaps_.back());
                    log_line(b);
                }
                if (skipped()) {
                    if (sound_ && sound_ == g_sound.get()) g_sound.reset();
                    sound_ = nullptr;
                } else {
                    fade_sound(&app_, g_sound_gen, mono());
                }
                App* a = &app_;
                if (!a->cfg.flag("intro_seen")) {
                    a->cfg.set("intro_seen", true);
                    a->save_now();
                }
                a->after(1, [a] {
                    a->remove_cover();
                    a->end_intro_look();
                    a->maybe_tutorial();
                });
                return;
            }
            if (shown) app_.invalidate();
            frame();
        });
    }
};

void App::end_intro_look() {
    if (reveal_ < 0 && !intro_clear_) return;
    reveal_ = -1;
    intro_clear_ = false;
    apply_glass();
    relayout();
    invalidate();
}

void App::play_intro() {
    if (has_cover()) return;
    reveal_ = 0;
    intro_clear_ = true;
    apply_glass();
    auto w = std::make_unique<Intro>(*this);
    Intro* raw = w.get();
    ++g_sound_gen;
    g_sound.reset();
    bool quiet = std::getenv("YOIZENTRA_NOACTIVATE") || std::getenv("YOIZENTRA_OFFLINE") || std::getenv("YOIZENTRA_INTRO");
    bool check = std::getenv("YOIZENTRA_SOUND_CHECK") != nullptr;
    if (v_intro_snd.get() && (!quiet || check)) g_sound = IntroSound::load(LEAD);
    if (check) {
        if (g_sound) g_sound->volume(0);
        log_line(g_sound ? "intro sound: ok" : "intro sound: failed");
    }
    set_cover(std::move(w));
    if (g_sound) {
        raw->attach_sound(g_sound.get());
        g_sound->play();
    }
    raw->start();
    raw->focus();
}

}
