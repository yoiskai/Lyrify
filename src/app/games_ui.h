#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/app.h"
#include "games/free_games.h"

namespace ly::app {

class GamesBrowser;

class GamesUi {
public:
    explicit GamesUi(App& app);
    ~GamesUi();

    static void paint_mark(Canvas& c, RectF r, Color col);
    static void paint_steam(Canvas& c, RectF r, Color col);
    static void paint_epic(Canvas& c, RectF r, Color col);
    std::string account_name(bool steam) const { return account(steam ? "steam" : "epic"); }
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
    void sign_in(bool steam);
    void sign_out(bool steam);
    void import_cookie(bool steam, const std::string& value, std::function<void(bool)> done);

private:
    using FreeGame = games::FreeGame;
    App& app;
    std::unique_ptr<GamesBrowser> br_;
    Json st_;
    std::vector<FreeGame> free_;
    bool checking_ = false;
    int pending_ = 0;
    double owned_at_ = 0;
    std::set<std::string> epic_retry_;
    std::string phase_, error_;
    std::map<std::string, Box*> boxes_;
    std::set<std::string> dirty_;
    std::map<std::string, gfx::Image::Ptr> pics_;
    std::set<std::string> pic_pending_;
    bool redraw_pending_ = false;
    UINT_PTR loop_ = 0;
    std::string btn_key_;

    GamesBrowser& browser();
    void save();
    std::string account(const std::string& store) const;
    void set_account(const std::string& store, const std::string& name);
    void signed_in(bool steam);
    std::string status(const std::string& key) const;
    void set_status(const std::string& key, const std::string& s);
    bool wants(const FreeGame& g, bool manual) const;
    double last_check() const;
    int hours() const;

    void check(bool manual);
    void on_found(std::vector<FreeGame> list, const std::string& err, bool manual);
    void steam_job(std::vector<FreeGame> items, bool claim);
    void epic_job(const FreeGame& g);
    void epic_owned(std::function<void()> then, bool retried = false);
    void epic_refresh(std::function<void(bool ok)> then);
    void claim_one(const std::string& key);
    void tried(const std::string& key);
    bool was_tried(const std::string& key) const;
    bool in_history(const std::string& key) const;
    void got_it(const FreeGame& g);
    void forget(const std::string& key);
    void recheck_epic(int ms);
    bool open_in_epic(const FreeGame& g, bool automatic);
    void job_done();
    void claimed(const FreeGame& g, bool by_hand = false);
    void webhook(const std::string& headline, const FreeGame* g, bool report);
    void loop();

    void refresh();
    void render(const std::string& key);
    gfx::Image::Ptr pic(const std::string& url);
    void game_row(Box* parent, const FreeGame& g, bool history, double when, bool by_hand = false);
    Widget* status_ctrl(Box* parent, const FreeGame& g);
    void fill_free(Box* b);
    void fill_claimed(Box* b);
    void fill_accounts(Box* b);
    void page_auto(Box* p);
};

}
