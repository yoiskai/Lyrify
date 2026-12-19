#pragma once
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/app.h"

namespace ly::roblox {
class RobloxScan;
}
namespace ly::wrapped {
struct ScanMsg;
}

namespace ly::app {

class RobloxUi {
public:
    explicit RobloxUi(App& app);
    std::pair<std::string, std::string> rpc_status() const;
    ~RobloxUi();

    static void paint_mark(Canvas& c, RectF r, Color col);

    std::vector<PageDef> page_list() const;
    std::vector<PageDef> menu_pages() const;
    void build_page(const std::string& key, Box* p);
    void on_show(const std::string& key);
    void on_theme();
    void toggle();
    bool update_view(bool hidden);
    void shutdown();

private:
    App& app;
    std::shared_ptr<roblox::RobloxScan> scan_;
    std::shared_ptr<const Json> res_;
    int64_t done_ = 0, total_ = 0;
    std::string label_, error_;
    std::set<std::string> dirty_;
    std::map<std::string, Box*> boxes_;
    std::map<std::string, gfx::Image::Ptr> pics_;
    Box* form_ = nullptr;
    Box* loader_ = nullptr;
    Label* load_lbl_ = nullptr;
    Painter* load_cv_ = nullptr;
    float load_frac_ = 0;
    std::string gate_mode_;
    Label* prog_lbl_ = nullptr;
    Painter* bar_ = nullptr;
    float bar_frac_ = 0;

    bool running() const;
    void on_msg(const wrapped::ScanMsg& m);
    void refresh_all();
    void render(const std::string& key);
    void del();
    int days() const;
    gfx::Image::Ptr pic(const std::string& key, float px);
    Widget* user_pic(Widget* parent, int64_t id, float px, const std::string& name);
    Widget* game_pic(Widget* parent, int64_t id, float px, const std::string& name);

    void page_start(Box* p);
    void page_scan(Box* p);
    void fill_overview(Box* box, const Json& r);
    void fill_games(Box* box, const Json& r);
    void fill_robux(Box* box, const Json& r);
    void fill_friends(Box* box, const Json& r);
    void fill_profile(Box* box, const Json& r);
};

}
