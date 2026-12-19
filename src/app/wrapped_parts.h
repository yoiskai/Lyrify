#pragma once
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/wrapped_ui.h"
#include "wrapped/profile_book.h"
#include "wrapped/scan.h"
#include "wrapped/util.h"
#include "wrapped/voice_tracker.h"
#include "wrapped/wiper.h"

namespace ly::app {

class Story;

struct WrappedUi::Impl {
    std::set<std::string> hidden;
    std::shared_ptr<wrapped::ProfileBook> book;
    std::shared_ptr<wrapped::VoiceTracker> voice;
    std::shared_ptr<wrapped::WrappedScan> scan;
    std::shared_ptr<const Json> wrapped;
    double names_at = 0;
    std::shared_ptr<wrapped::WrappedScan> who_scan;
    std::shared_ptr<const Json> who;
    std::string who_err, who_label;
    float who_frac = 0;
    Box* who_box = nullptr;
    Label* who_lbl = nullptr;
    Painter* who_bar = nullptr;
    bool who_running() const { return who_scan && who_scan->alive(); }
    int64_t prog_done = 0, prog_total = 0;
    std::string prog_label;
    int64_t ex_msgs = 0;
    double ex_eta = -1;
    std::string error;
    bool story_pending = false;
    int voice_ver = 0;
    std::shared_ptr<const Json> view;
    const Json* view_src = nullptr;
    std::string view_hid;
    int view_voice = -1;

    std::set<std::string> dirty;
    std::map<std::string, Box*> boxes;
    std::map<std::string, gfx::Image::Ptr> pics;

    Label* vc_lbl = nullptr;
    Label* vc_lbl2 = nullptr;
    Label* prog_lbl = nullptr;
    Painter* bar = nullptr;
    float bar_frac = 0;
    Box* form = nullptr;
    Box* loader = nullptr;
    Painter* load_cv = nullptr;
    Label* load_lbl = nullptr;
    Label* load_eta = nullptr;
    Painter* load_bar = nullptr;
    float load_frac = 0;
    std::string gate_mode;
    UINT_PTR voice_job = 0;
    bool clear_armed = false;
    Story* story = nullptr;

    Box* save_box = nullptr;
    bool save_busy = false;
    std::string save_err, save_name, save_dir;
    std::vector<std::pair<std::string, std::string>> save_files;
    gfx::Image::Ptr save_av, save_bn;
    std::string save_color;

    std::shared_ptr<wrapped::MessageWiper> wipe;
    bool wipe_live = false, wipe_demo = false, wipe_armed = false, wipe_clear_armed = false;
    int wipe_arm_gen = 0;
    std::string wipe_chat, wipe_label, wipe_err;
    int64_t wipe_del = 0, wipe_fail = 0, wipe_total = -1;
    double wipe_eta = -1, wipe_rate = 0;
    struct Fed {
        std::string text;
        double ts;
        bool ok;
        std::string err;
    };
    std::deque<Fed> wipe_feed;
    Json wipe_hist;
    std::set<size_t> wipe_open;
    Box *wipe_box = nullptr, *wipe_btn_box = nullptr, *wipe_feed_box = nullptr, *wipe_hist_box = nullptr;
    Label *wipe_lbl = nullptr, *wipe_title = nullptr;
    Label* wipe_n[4] = {};
    Painter* wipe_bar = nullptr;
    Painter* wipe_feed_cv = nullptr;
    float wipe_feed_off = 0;
    bool wipe_hist_all = false;
    struct PickItem {
        std::string id, name, sub, uid;
    };
    std::vector<PickItem> pick_items;
    bool pick_open = false, pick_busy = false, pick_watch = false;
    std::string pick_err, picked_id, picked_name;
    Box* pick_box = nullptr;
    Label* picked_lbl = nullptr;

    bool running() const { return scan && scan->alive(); }
};

Color hexc(const char* h);

class Pill : public Widget {
public:
    Pill(std::string text, std::function<void()> cmd, bool light = true, float pt = 11);
    std::string text;
    std::function<void()> cmd;
    bool light;
    bool glass = false;
    gfx::Font font;
    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
    bool wants_mouse() const override { return true; }
    Cursor cursor() const override { return Cursor::Hand; }
    void on_enter() override { invalidate(); }
    void on_leave() override { invalidate(); }
    void on_up(const MouseEv&, bool inside) override {
        if (inside && cmd) cmd();
    }
};

void paint_story_bg(Canvas& c, RectF r, const wrapped::StoryTheme& th, float radius, unsigned seed,
                    bool banner = false);

class Banner : public Widget {
public:
    Banner(float h, const wrapped::StoryTheme& th, std::function<void(Canvas&, RectF)> draw);
    wrapped::StoryTheme th;
    std::function<void(Canvas&, RectF)> draw;
    Pill* pill = nullptr;
    void layout(RectF r) override;
    void paint(Canvas& c) override;
    bool is_frame() const override { return true; }
};

class Avatar : public Widget {
public:
    Avatar(float size, gfx::Image::Ptr img, std::string label, std::string seed, float radius_k = 0.5f);
    gfx::Image::Ptr img;
    std::string label, seed;
    float radius_k;
    void paint(Canvas& c) override;
};
void paint_avatar(Canvas& c, RectF r, const gfx::Image::Ptr& img, const std::string& label, const std::string& seed,
                  float radius_k);

class EmojiPic : public Widget {
public:
    EmojiPic(float size, std::string key, gfx::Image::Ptr img);
    std::string key;
    gfx::Image::Ptr img;
    SizeF measure_self(float max_w) override;
    void paint(Canvas& c) override;
};
void paint_emoji(Canvas& c, RectF r, const std::string& key, const gfx::Image::Ptr& img, Color text);
bool emoji_drawable(const std::string& key);

void paint_bar(Canvas& c, RectF r, const std::vector<std::pair<float, Color>>& parts);
Painter* bar_widget(Widget* parent, std::vector<std::pair<float, Color>> parts, float h = 8);

}
