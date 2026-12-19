#pragma once
#include <windows.h>

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/app.h"
#include "tiktok/tiktok.h"

struct ITaskbarList3;

namespace ly::app {

class GamesBrowser;

class TikTokUi {
public:
    std::pair<std::string, std::string> rpc_status() const;
    explicit TikTokUi(App& app);
    ~TikTokUi();

    static void paint_mark(Canvas& c, RectF r, Color col);
    std::string account_name() const { return st_["account"].str(); }
    int badge() const;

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
    void sign_out();
    void import_cookie(const std::string& value, std::function<void(bool)> done);
    void on_signed_in();

private:
    App& app;
    std::unique_ptr<GamesBrowser> br_;
    Json st_;
    BoolVar v_streak, v_stories, v_viewer, v_notify, v_hook_dl;
    StrVar v_text, v_after, v_every, v_hook;
    StrVar v_add_chat, v_add_person, v_input;
    std::vector<std::string> chat_names_;
    bool loading_chats_ = false;

    std::string wipe_kind_, wipe_mode_, wipe_note_, confirm_kind_;
    int wipe_n_ = 0, wipe_total_ = -1;
    bool wipe_stop_ = false;
    double wipe_t0_ = 0;
    int wipe_n0_ = 0;
    UINT_PTR confirm_timer_ = 0;

    int stories_pending_ = 0;
    bool streak_busy_ = false;
    bool dl_busy_ = false;
    std::string dl_note_, story_note_, error_;
    std::string ua_;
    std::map<std::string, Box*> boxes_;
    std::set<std::string> dirty_;
    std::map<std::wstring, gfx::Image::Ptr> thumbs_;
    UINT_PTR loop_ = 0;
    UINT_PTR seen_timer_ = 0;
    std::string btn_key_;
    ITaskbarList3* taskbar_ = nullptr;
    HICON overlay_ = nullptr;
    int overlay_n_ = -1;

    GamesBrowser& browser();
    void save();
    void load_settings();
    fs::path folder() const;
    fs::path user_dir(const std::string& user) const;
    Json& chat(const std::string& name);
    Json& person(const std::string& user);
    bool signed_in() const { return !account_name().empty(); }
    bool busy() const { return stories_pending_ > 0 || streak_busy_ || dl_busy_ || !wipe_kind_.empty(); }

    void loop();
    void streak_due();
    void send_streak(const std::string& name, bool manual);
    void load_chat_names();
    void check_stories(bool manual);
    void check_person(const std::string& user, bool manual, std::vector<std::string> others = {});
    void got_stories(const std::string& user, const Json& info, const Json& items, bool manual);
    void story_saved(const std::string& user, const std::string& id, double created,
                     const std::vector<fs::path>& files);
    void download(const std::string& text);
    void save_item(const Json& item, const std::string& kind);
    void save_avatar(const Json& info);
    void with_cookies(std::function<void(std::string cookie, std::string ua)> fn);
    void webhook(const std::string& text, const std::vector<fs::path>& files, bool report);
    void who_am_i(std::function<void()> then = {});
    void wipe(const std::string& kind);
    void wipe_run(const std::string& kind, const std::string& mode);
    void wipe_end(const std::string& msg, const char* icon);
    void stop_wipe();
    void fill_wipe(Box* b, const std::string& kind);
    void mark_seen();
    void set_taskbar(int n);
    void choose_folder();

    void refresh();
    void render(const std::string& key);
    gfx::Image::Ptr thumb(const fs::path& p);
    void need_sign_in(Box* b);
    void fill_streak(Box* b);
    void fill_download(Box* b);
    void fill_stories(Box* b);
    void fill_account(Box* b);
    void file_row(Box* b, const Json& x, bool story);
};

}
