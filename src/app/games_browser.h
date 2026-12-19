#pragma once
#include <windows.h>

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "core/json.h"

struct ICoreWebView2Frame;

namespace ly::app {

class GamesBrowser {
public:
    enum class Store { Steam, Epic, TikTok, Facebook };
    using OnMsg = std::function<bool(const Json&)>;
    using Done = std::function<void(const std::string& err)>;

    GamesBrowser(HWND owner, float scale, bool dark, std::wstring profile = L"Games", std::wstring title = L"Yoizentra Games");
    ~GamesBrowser();

    void job(const std::wstring& url, const std::string& script, int timeout_ms, OnMsg on_msg, Done done,
             int quiet_ms = 0);
    void extend(int ms);
    void sign_in(Store s, Done done);
    void sign_out(Store s, std::function<void()> done);
    void session(Store s, std::function<void(const std::string& value)> fn);
    void import_session(Store s, const std::string& value, std::function<void(bool ok)> done);
    void cookie_header(const std::wstring& uri, std::function<void(const std::string&)> fn);
    void type_text(const std::string& text, bool enter);
    void type_keys(const std::string& text);
    void click_at(double x, double y);
    void snap(double x, double y, double w, double h, std::function<void(std::string)> done);
    void reveal(const std::wstring& title, bool activate);
    void conceal();
    void set_lite(bool on) { lite_ = on; }
    void set_size(int w, int h) {
        size_w_ = w;
        size_h_ = h;
    }
    bool busy() const { return cur_ != nullptr || !jobs_.empty(); }
    void stop_all();
    void cancel();

private:
    struct Job {
        int id = 0;
        std::wstring url;
        std::string script;
        int timeout_ms = 0;
        int quiet_ms = 0;
        OnMsg on_msg;
        Done done;
        bool login = false;
        bool saw_login = false;
        std::string cookie_names;
        Store store = Store::Steam;
    };
    HWND owner_;
    std::wstring profile_, title_;
    float scale_;
    bool dark_;
    HWND hwnd_ = nullptr;
    struct Wv;
    std::unique_ptr<Wv> wv_;
    bool starting_ = false;
    std::deque<std::shared_ptr<Job>> jobs_;
    std::shared_ptr<Job> cur_;
    std::deque<std::function<void()>> ready_q_;
    int next_id_ = 1;
    bool visible_ = false;
    std::wstring shown_title_;
    bool lite_ = false;
    int size_w_ = 520, size_h_ = 760;
    int blocked_ = 0;
    RECT home_{};
    void park();

    void ensure(std::function<void()> then);
    void start_browser();
    void pump();
    void finish(const std::string& err);
    void on_loaded();
    std::string wrap(const Job& j) const;
    void inject_frame(ICoreWebView2Frame* f);
    void on_message(const std::wstring& text);
    void check_login();
    void cookies(const std::wstring& uri, std::function<void(std::map<std::string, std::string>)> fn);
    void resize();
    void close_browser();
    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp);
};

}
