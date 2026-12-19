#pragma once
#include <memory>
#include <string>
#include <vector>

#include <functional>
#include <tuple>

#include "app/app.h"

namespace ly::wrapped {
struct ScanMsg;
struct WipeMsg;
}

namespace ly::app {

class WrappedUi {
public:
    explicit WrappedUi(App& app);
    ~WrappedUi();

    void start();
    void shutdown();

    gfx::Image::Ptr logo(int px_dip);
    std::vector<PageDef> page_list() const;
    std::vector<PageDef> menu_pages() const;
    void build_page(const std::string& key, Box* p);
    void on_show(const std::string& key);
    void on_theme();
    void on_enter_category();
    void toggle();
    bool update_view(bool hidden);
    void voice_sync();
    void voice_sync_soon();
    std::vector<std::string> hidden_sorted() const;

    struct Impl;
    std::unique_ptr<Impl> d;
    App& app;

    std::shared_ptr<const Json> view();
    int days() const;
    std::string token() const;
    gfx::Image::Ptr pic_file(const std::string& fname, float px_dip);
    gfx::Image::Ptr user_img(const std::string& uid, const Json& entry);
    gfx::Image::Ptr guild_img(const std::string& gid, const Json& entry);
    gfx::Image::Ptr emoji_img(const std::string& key);
    Widget* user_pic(Widget* parent, const std::string& uid, float px, const std::string& name,
                     const Json& entry = Json());
    Widget* guild_pic(Widget* parent, const std::string& gid, float px, const std::string& name,
                      const Json& entry = Json());
    void story();
    void story_closed();
    void refresh_all();
    void render(const std::string& key);
    void page_save(Box* p);
    void fill_save();
    void save_profile(std::string uid);
    void page_delete(Box* p);
    void wipe_click();
    void wipe_button();
    bool wipe_running() const;
    void on_wipe_msg(const wrapped::WipeMsg& m);
    std::string wipe_stats(int which) const;
    void update_wipe();
    void fill_wipe();
    void fill_wipe_feed();
    std::string wipe_sub() const;
    void fill_wipe_history();
    std::pair<std::string, std::string> rpc_status() const;
    void open_picker();
    void fill_picker();
    void show_picked();
    void voice_refresh();
    void clear_profiles();
    void del();
    std::string eta() const;

private:
    void on_scan_msg(const wrapped::ScanMsg& m);
    void on_who_msg(const wrapped::ScanMsg& m);
    Json voice_log();
    std::pair<std::string, Color> voice_status();
    void when_ready(std::function<void()> fn);
    void draw_loader(Canvas& c, RectF r);

    void page_start(Box* p);
    void page_scan(Box* p);
    void fill_overview(Box* box, const Json& w);
    void fill_people(Box* box, const Json& w);
    void person_card(Box* box, const Json& p, int days);
    void look_up(const std::string& uid);
    void fill_who();
    void fill_voice(Box* box, const Json& w);
    void fill_servers(Box* box, const Json& w);
    void fill_fun(Box* box, const Json& w);
    void fill_profiles(Box* box, const Json& w);

public:
    void tiles(Box* parent, const std::vector<std::tuple<std::string, std::string, const char*, Color>>& items,
               int cols = 4);
    void rank_row(Box* parent, int i, const std::string& title, const std::string& sub, const std::string& value,
                  std::vector<std::pair<float, Color>> parts, std::function<Widget*(Widget*)> pic, bool sep,
                  std::pair<std::string, std::function<void()>> action = {});
    void lines(Box* card, const std::vector<std::tuple<const char*, Color, std::string>>& rows);
    void chart(Box* parent, std::vector<double> vals, std::vector<std::string> labels, int every = 1,
               float height = 120);
    void emoji_grid(Box* parent, const Json& items, int per_row = 8, float big = 52, float small = 40);
    void chips(Box* parent, const std::vector<std::pair<std::string, std::string>>& items, int per_row = 6);
    struct PicTile {
        gfx::Image::Ptr img;
        std::string name, count;
    };
    void pic_grid(Box* parent, const std::vector<PicTile>& items, int per_row = 6, float side = 86);
    gfx::Image::Ptr wrapped_pic(const std::string& key);
};

}
