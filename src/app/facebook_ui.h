#pragma once
#include <windows.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/app.h"
#include "core/paths.h"
#include "discord/webhook.h"

namespace ly::app {

class GamesBrowser;

class FacebookUi {
public:
    explicit FacebookUi(App& app);
    ~FacebookUi();

    static void paint_mark(Canvas& c, RectF r, Color col);
    std::string account_name() const { return st_["account"].str(); }
    std::pair<std::string, std::string> rpc_status() const;

    std::vector<PageDef> page_list() const;
    std::vector<PageDef> menu_pages() const;
    void build_page(const std::string& key, Box* p);
    void on_show(const std::string& key);
    void on_theme();
    void toggle();
    bool update_view(bool hidden);
    void start();
    void shutdown();
    void sign_in();
    void import_cookie(const std::string& value, std::function<void(bool)> done);
    void sign_out();

private:
    App& app;
    std::unique_ptr<GamesBrowser> br_;
    Json st_;
    BoolVar v_auto, v_videos, v_full, v_all, v_visible, v_theirs;
    bool pin_shaken_ = false;
    int downloading_ = 0;
    StrVar v_pin;
    bool pin_bad_ = false;
    std::string pin() const;
    std::string base_js() const;
    bool pin_msg(const Json& m);
    StrVar v_every;
    struct GalItem {
        std::wstring path;
        std::string chat;
        double when = 0;
        bool video = false;
    };
    std::vector<GalItem> gal_;
    double gal_scanned_ = 0;
    bool gal_scanning_ = false;
    std::string gal_chat_;
    size_t gal_limit_ = 120;
    std::map<std::wstring, gfx::Image::Ptr> gthumbs_;
    std::set<std::wstring> thumb_pending_;
    bool thumb_redraw_ = false;
    void scan_gallery();
    gfx::Image::Ptr gal_thumb(const std::wstring& path);
    void thumb_done(std::wstring path, gfx::Image::Ptr pic);
    void fill_gallery(Box* b);
    StrVar v_hook, v_hook_gap, v_hook_text;
    std::vector<std::wstring> sel_;
    std::vector<std::wstring> shown_;
    Box* send_bar_ = nullptr;
    bool sending_ = false, send_stop_ = false, send_flight_ = false;
    std::deque<std::wstring> send_left_;
    std::string send_url_, send_text_, send_trouble_;
    int send_total_ = 0, send_done_ = 0, send_failed_ = 0, send_tries_ = 0;
    UINT_PTR send_timer_ = 0;
    int hook_gap() const;
    bool picking() const;
    void fill_send(Box* b);
    void fill_send_bar();
    void picked_changed();
    void pick(const std::wstring& path);
    void send_start();
    void send_next();
    void send_reply(const std::wstring& path, HookReply r);
    void send_end(const std::string& dead = {});
    std::vector<std::pair<std::string, std::string>> picks_;
    bool loading_chats_ = false;
    std::string running_;
    std::deque<std::pair<std::string, bool>> queue_;
    int run_new_ = 0;
    int run_seen_ = 0;
    std::string note_, error_;
    std::map<std::string, Box*> boxes_;
    std::set<std::string> dirty_;
    std::map<std::wstring, gfx::Image::Ptr> thumbs_;
    UINT_PTR loop_ = 0;
    UINT_PTR redraw_ = 0;

    GamesBrowser& browser();
    void save();
    void load_settings();
    fs::path folder() const;
    fs::path chat_dir(const Json& chat) const;
    Json* chat(const std::string& link);
    Json& add_chat(const std::string& name, const std::string& link);
    bool signed_in() const { return !account_name().empty(); }
    bool busy() const { return !running_.empty() || loading_chats_; }

    void loop();
    void download_all(bool everything, bool listed = false);
    void download_chat(const std::string& link, bool everything);
    void next_in_queue();
    void save_file(const std::string& link, const Json& m, const std::string* raw = nullptr);
    void fetch_file(const std::string& link, const Json& m);
    void load_chat_names(std::function<void()> then = {});
    void show_chat(const std::string& link, const std::string& name);
    void who_am_i();
    void choose_folder();
    void on_signed_in();

    void refresh();
    void redraw_soon();
    void render(const std::string& key);
    gfx::Image::Ptr thumb(const fs::path& p);
    void need_sign_in(Box* b);
    void fill_photos(Box* b);
    void fill_config(Box* b);
    void fill_account(Box* b);
};

}
