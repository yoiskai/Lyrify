#pragma once
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/lyrics_view.h"
#include "core/config.h"
#include "core/json.h"
#include "core/stats.h"
#include "core/sync.h"
#include "discord/api.h"
#include "discord/rpc.h"
#include "lyrics/finder.h"
#include "lyrics/store.h"
#include "media/smtc.h"
#include "sharing/engine.h"
#include "sharing/state.h"
#include "sharing/watcher.h"
#include "ui/controls.h"
#include "ui/window.h"

namespace ly::app {

using namespace ly::ui;
using ui::Box;

class Overlay;
class Tray;
class WrappedUi;
class Shell;
class ProfileChip;
class RobloxUi;
class GamesUi;
class TikTokUi;
class FacebookUi;
class LoginWindow;
class TopTabs;

struct PageDef {
    std::string key;
    const char* glyph;
    std::string label;
    std::string section = {};
};
const std::vector<PageDef>& lyrics_pages();
const std::vector<PageDef>& settings_pages();

class App : public ui::Window {
public:
    explicit App(bool start_hidden);
    ~App() override;

    void post(std::function<void()> fn);
    UINT_PTR after(int ms, std::function<void()> fn);
    void cancel(UINT_PTR& id);
    void bg(std::function<void()> work);

    void toast(const std::string& text, const char* icon = glyph::INFO, int ms = 3200);
    void show_page(const std::string& key, bool animate = true);
    void show_window(bool fade = true);
    void quit();

    Config cfg;
    Stats stats;
    LyricsStore store;
    LyricsFinder finder{store, cfg};
    SharedState state;
    Live live;
    std::shared_ptr<Engine> engine;
    std::unique_ptr<Watcher> watcher;
    std::unique_ptr<MediaThread> media;
    std::atomic<bool> hidden_flag{false};
    std::atomic<bool> watch_slow{false};

    StrVar v_sp, v_dc, v_emoji, v_lines, v_interval, v_shift, v_mode, v_src, v_theme, v_stats_view;
    BoolVar v_pause, v_fallback, v_brackets, v_quotes, v_anim, v_intro, v_intro_snd, v_tray, v_auto, v_boot, v_incog, v_glass;
    BoolVar v_overlay, v_ov_next;
    StrVar v_ov_size, v_cat, v_srv_search;
    StrVar v_wr_token, v_wr_days, v_wr_who, v_dc_save, v_dc_del, v_dc_what, v_dc_pick;
    BoolVar v_wr_voice;
    BoolVar v_rpc, v_rpc_detail, v_rpc_btn;
    IconButton* theme_btn_ = nullptr;
    StrVar v_card_color, v_card_opacity;
    StrVar v_bg, v_opacity;
    BoolVar v_blur;
    StrVar v_rb, v_rb_days;
    BoolVar v_gm_auto, v_gm_steam, v_gm_epic, v_gm_dlc, v_gm_ping, v_gm_epic_app;
    StrVar v_gm_hours, v_gm_hook;
    StrVar v_nav_search;
    std::string accent_name = "mono";
    std::string prev_cat_ = "songs";
    std::string ov_pos;
    std::string category = "songs";
    std::map<std::string, std::string> last_page;

    Box* stage_page(const std::string& key);
    void header(Box* p, const std::string& key, const std::string& title, const std::string& sub);
    Widget* row(Box* parent, const std::string& title, const std::string& desc, std::unique_ptr<Widget> ctrl,
                bool sep = true);
    void section(Box* p, const std::string& text);
    Label* eyebrow(Widget* parent, const std::string& text);
    Label* label(Widget* parent, const std::string& text, const gfx::Font& f, Ink color = Ink(&Theme::text),
                 bool wrap = false);
    void on_setting(bool affects_engine);
    void save_now();
    bool running() const { return engine && engine->alive(); }
    int ov_size() const;
    int shift_ms() const;
    std::string page() const { return page_; }
    bool built(const std::string& key) const { return built_.count(key) != 0; }
    void retheme();
    Color np_color() const { return art_color_ ? *art_color_ : T().accent; }
    void media_cmd(const std::string& action, double arg = 0.0);
    gfx::Image::Ptr logo(int px, bool themed);
    std::unique_ptr<WrappedUi> wr;
    std::unique_ptr<RobloxUi> rb;
    std::unique_ptr<GamesUi> gm;
    std::unique_ptr<TikTokUi> tt;
    std::unique_ptr<FacebookUi> fb;
    void set_cover(std::unique_ptr<Widget> w);
    void remove_cover();
    void play_intro();
    void check_update(bool manual);
    void install_update(const std::filesystem::path& next);
    void after_update_start(bool updated);
    void auto_check();
    void update_demo();
    void show_tutorial();
    void page_cookies(Box* p);
    void rpc_start();
    void rpc_tick();
    void rpc_section(Box* p);
    std::pair<std::string, std::string> rpc_doing();
    std::unique_ptr<DiscordRpc> rpc_;
    double rpc_t0_ = 0;
    std::string rpc_img_ = "yoizentra";
    Label* rpc_lbl_ = nullptr;
    void pick_color(RectF anchor, const std::string& start, std::function<void(const std::string&)> live);
    void guide_tick(Widget* how, Widget* art, std::shared_ptr<int> gen, int mine);
    StrVar v_ck_steam, v_ck_epic, v_ck_tt, v_ck_fbu, v_ck_fb;
    void maybe_tutorial();
    bool update_busy_ = false;
    bool upd_loading_ = false;
    bool upd_later_ = false;
    bool upd_watch_ = false;
    void watch_update();
    std::shared_ptr<struct UpdateInfo> pending_upd_;
    Button* upd_btn_ = nullptr;
    void show_update_prompt(bool wait_for_cover);
    void set_pending_update(std::shared_ptr<struct UpdateInfo> u);
    void end_intro_look();
    static RectF reveal_rect(RectF r, float o) {
        auto ez = [](float x) {
            x = 1 - std::clamp(x, 0.0f, 1.0f);
            return 1 - x * x * x * x;
        };
        float w = r.w * ez(o / 0.65f), h = r.h * (0.008f + 0.992f * ez((o - 0.16f) / 0.84f));
        return {r.cx() - w / 2, r.cy() - h / 2, w, h};
    }
    float reveal_ = -1;
    bool intro_clear_ = false;
    bool has_cover() const;

protected:
    LRESULT handle(UINT msg, WPARAM wp, LPARAM lp) override;
    bool on_shortcut(unsigned vk, bool ctrl, bool shift, bool alt) override;
    void on_wheel_unused(float delta) override;
    void after_paint(Canvas& c) override;

private:
    friend class Shell;
    friend class WrappedUi;
    friend class RobloxUi;
    friend class GamesUi;
    friend class TikTokUi;
    friend class FacebookUi;
    friend class Intro;
    friend class Tutorial;
    void init_vars();
    void build_ui();
    void rebuild_sidebar();
    void gate(const std::string& cat);
    std::map<std::string, std::string> gate_sig_;
    std::set<std::string> menu_hidden_;
    bool is_hidden(const std::string& key) const { return menu_hidden_.count(key) > 0; }
    bool page_shown(const std::string& key) const { return !is_hidden(key) || key == page_; }
    std::vector<std::string> shown_cats() const;
    std::vector<PageDef> menu_pages_of(const std::string& cat) const;
    void set_hidden(const std::string& key, bool hide);
    void after_menu_change();
    void unhide_all();
    void update_hidden_row();
    void menu_editor(Box* card);
    void set_menu_edit(bool on);
    struct MenuEdit {
        std::string key, cat;
        std::unique_ptr<BoolVar> shown;
        Toggle* tg = nullptr;
        Widget* row = nullptr;
    };
    std::vector<std::unique_ptr<MenuEdit>> menu_rows_;
    bool menu_sync_ = false;
    bool menu_editing_ = false;
    Label* hidden_lbl_ = nullptr;
    Widget* unhide_btn_ = nullptr;
    Button* edit_btn_ = nullptr;
    Box* menu_tree_ = nullptr;
    struct CatInfo {
        std::string key, label;
        const char* glyph = nullptr;
        gfx::Image::Ptr img;
        std::function<void(Canvas&, RectF, Color)> shape;
    };
    CatInfo cat_info(const std::string& c);
    std::vector<PageDef> pages_of(const std::string& c) const;
    std::string cat_of(const std::string& page_key) const;
    void nav_go(const std::string& key);
    void update_topbar();
    void toggle_side();
    void go_hist(int d);
    void accounts_menu(RectF anchor, bool up);
    std::vector<PageDef> page_list() const;
    std::string start_page() const;
    void ensure_page(const std::string& key);
    void apply_theme(bool animate);
    void style_frame();
    void apply_glass();
    void on_category();
    void toggle_current();
    void toggle();
    void on_close();
    void hide_window();
    void tick();
    void schedule_tick(int ms);
    void set_background(bool on);
    bool update_view(bool hidden);
    void update_tray(const std::string& status_name);
    void draw_status_dot(Canvas& c, RectF r);
    std::string emoji_preview() const;
    bool collect(bool strict, Json& out);
    void apply_boot();
    void sync_overlay();
    bool overlay_update();
    void close_toast(bool now = false);
    void save_geometry();

    void page_now(Box* p);
    void page_stats(Box* p);
    void fill_stats(Box* box);
    void stats_original(Box* p);
    void stats_compact(Box* p);
    void stats_footer(Box* p);
    void update_stats_view();
    void reset_stats();
    void page_accounts(Box* p);
    void field_block(Box* parent, const std::string& title, const std::string& desc, StrVar* var);
    void page_status(Box* p);
    void page_lyrics(Box* p);
    void update_src_status();
    void check_spotify();
    void page_look(Box* p);
    void page_feedback(Box* p);
    void send_feedback();
    void feedback_nudge_tick();
    void show_feedback_nudge();
    StrVar v_fbk_kind{"feedback"}, v_fbk_text, v_fbk_contact;
    BoolVar v_fbk_info{true};
    Button* fbk_send_ = nullptr;
    TextArea* fbk_area_ = nullptr;
    bool fbk_sending_ = false;
    int cat_ticket_ = 0;
    double fbk_last_ = -1e9;
    void page_general(Box* p);
    void render_art(std::shared_ptr<const std::string> data);
    void render_profile(bool force = false);
    void load_profile();
    std::string frame_key_;
    void style_frame_now();
    void profile_poll();
    double profile_at_ = 0;
    void update_side_profile();
    void show_page_in(const std::string& cat, const std::string& key);
    void discord_login();
    void discord_logout();
    void spotify_login();
    void roblox_login();
    void copy_lyrics();
    void nudge(int d);
    void seek_ms(double ms);

    void load_saved_servers();
    void save_servers();
    void load_guilds();
    void start_scan(bool all);
    void refresh_guilds(bool scroll_top = false);
    void refresh_emojis();
    void pick_guild(const GridItem& it);
    void pick_emoji(const GridItem& it);
    void hover_emoji(const GridItem* it);
    gfx::Image::Ptr photo(const std::string& url, bool fit);
    void schedule_redraw(bool emojis);

    Shell* shell_ = nullptr;
    Nav* nav_ = nullptr;
    Nav* nav2_ = nullptr;
    TopTabs* top_ = nullptr;
    Field* search_ = nullptr;
    IconButton* back_btn_ = nullptr;
    IconButton* fwd_btn_ = nullptr;
    bool side_open_ = true;
    std::vector<std::pair<std::string, std::string>> hist_;
    int hist_i_ = -1;
    bool hist_nav_ = false;
    Widget* brand_ = nullptr;
    ProfileChip* chip_ = nullptr;
    std::shared_ptr<LoginWindow> login_;
    std::string chip_key_;
    Label* status_lbl_ = nullptr;
    Label* log_lbl_ = nullptr;
    Painter* dot_ = nullptr;
    Button* btn_ = nullptr;
    class Stage* stage_ = nullptr;
    std::map<std::string, ScrollView*> pages_;
    std::set<std::string> built_;
    std::string page_;
    std::string building_;
    std::string btn_key_;
    std::string dot_status_ = "idle";

    Painter* art_ = nullptr;
    gfx::Image::Ptr art_img_, av_img_;
    Painter* eq_ = nullptr;
    Label* play_lbl_ = nullptr;
    IconButton* play_btn_ = nullptr;
    Label* title_lbl_ = nullptr;
    Label* artist_lbl_ = nullptr;
    Label* t_left_ = nullptr;
    Label* t_right_ = nullptr;
    Painter* bar_ = nullptr;
    float bar_p_ = 0;
    bool eq_playing_ = false;
    Label* src_lbl_ = nullptr;
    Label* sync_lbl_ = nullptr;
    IconButton* ov_btn_ = nullptr;
    LyricsView* lyr_view_ = nullptr;
    Painter* av_ = nullptr;
    Label* dc_name_ = nullptr;
    Label* dc_user_ = nullptr;
    Label* dc_lbl_ = nullptr;
    int art_ver_shown_ = -1;
    std::shared_ptr<const std::string> art_data_;
    std::optional<Color> art_color_;
    std::optional<DiscordProfile> profile_;
    int profile_ver_ = 0;
    std::string profile_shown_;
    UINT_PTR profile_timer_ = 0;
    int play_shown_ = -1, ov_shown_ = -1;

    Box* stats_content_ = nullptr;
    struct StatLbl {
        Label* v;
        Label* sub;
    };
    std::map<std::string, StatLbl> stat_lbls_;
    struct TopRow {
        Label* name;
        Label* cnt;
        Painter* bar;
        float frac = 0;
        bool first = false;
    };
    std::map<std::string, std::vector<TopRow>> top_rows_;
    Painter* src_bar_ = nullptr;
    std::vector<std::pair<double, Color>> src_parts_;
    Label* src_legend_ = nullptr;
    Label* last_line_lbl_ = nullptr;
    Button* reset_btn_ = nullptr;
    bool reset_armed_ = false;
    double stats_next_ = 0;

    Label* src_dot_ = nullptr;
    Label* src_status_ = nullptr;
    std::string src_key_;
    bool sp_warned_ = false;

    Button* srv_btn_ = nullptr;
    Label* srv_hint_ = nullptr;
    ServerList* guild_list_ = nullptr;
    Label* emo_title_ = nullptr;
    IconGrid* emoji_grid_ = nullptr;
    std::vector<Json> guilds_;
    std::map<std::string, std::vector<Json>> guild_emojis_;
    std::string sel_guild_;
    std::map<std::string, gfx::Image::Ptr> img_cache_;
    std::set<std::string> img_pending_;
    bool scanning_ = false;
    int scan_done_ = 0, scan_total_ = 0;
    bool redraw_pending_ = false, redraw_emojis_ = false;

    struct ToastState {
        std::string text;
        const char* icon = nullptr;
        float y = 0;
        bool on = false;
        float shake = 0;
    } toast_;
    UINT_PTR toast_timer_ = 0;

    std::unique_ptr<Overlay> overlay_;
    std::unique_ptr<Tray> tray_;
    bool tray_hint_ = false;
    bool restart_hint_ = false;
    UINT_PTR save_timer_ = 0;
    UINT_PTR tick_timer_ = 0;
    int tick_ms_ = 0;
    bool background_ = false;
    bool sys_dark_ = true;
    bool dark_ = true;
    double last_autosave_ = 0;
    std::string last_geo_;
    bool quitting_ = false;
    Queue<std::function<void()>> inbox_;
    std::map<UINT_PTR, std::function<void()>> timers_;
    UINT_PTR next_timer_ = 100;
    std::map<std::string, gfx::Image::Ptr> logo_cache_;
};

}
