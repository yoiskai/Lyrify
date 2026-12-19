#include <windows.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <wrl.h>

#include <WebView2.h>

#include <cstdlib>
#include <filesystem>
#include <memory>

#include "app/app.h"
#include "core/paths.h"
#include "core/text.h"

namespace ly::app {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

static std::filesystem::path login_dir(const wchar_t* who) {
    return local_dir() / L"SignIn" / who;
}

class LoginWindow {
public:
    using Done = std::function<void(const std::string& token, const std::string& error)>;
    enum class Site { Discord, Spotify, Roblox };

    LoginWindow(Site site, HWND owner, float scale, bool dark, Done done) : site_(site), done_(std::move(done)) {
        HINSTANCE inst = GetModuleHandleW(nullptr);
        WNDCLASSEXW wc{sizeof wc};
        if (!GetClassInfoExW(inst, L"YoizentraLogin", &wc)) {
            wc = {sizeof wc};
            wc.lpfnWndProc = &LoginWindow::proc;
            wc.hInstance = inst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
            wc.hbrBackground = CreateSolidBrush(RGB(30, 31, 34));
            wc.lpszClassName = L"YoizentraLogin";
            RegisterClassExW(&wc);
        }
        int w = static_cast<int>(480 * scale), h = static_cast<int>(720 * scale);
        RECT or_{};
        GetWindowRect(owner, &or_);
        int x = (or_.left + or_.right - w) / 2, y = std::max<int>(0, (or_.top + or_.bottom - h) / 2);
        hwnd_ = CreateWindowExW(0, L"YoizentraLogin", base_title(), WS_OVERLAPPEDWINDOW, x, y, w, h, owner,
                                nullptr, inst, this);
        BOOL d = dark ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20  , &d, sizeof d);
        ShowWindow(hwnd_, std::getenv("YOIZENTRA_NOACTIVATE") ? SW_SHOWNOACTIVATE : SW_SHOW);

        std::error_code ec;
        auto dir = login_dir(site_ == Site::Discord ? L"Discord" : site_ == Site::Spotify ? L"Spotify" : L"Roblox");
        std::filesystem::remove_all(dir, ec);
        std::filesystem::create_directories(dir, ec);
        HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
            nullptr, dir.c_str(), nullptr,
            Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
                [this](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
                    if (FAILED(res) || !env || !hwnd_) {
                        fail("The sign-in window needs the Microsoft Edge WebView2 Runtime.");
                        return S_OK;
                    }
                    env_ = env;
                    env->CreateCoreWebView2Controller(
                        hwnd_, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                                   [this](HRESULT r2, ICoreWebView2Controller* ctl) -> HRESULT {
                                       if (FAILED(r2) || !ctl || !hwnd_) {
                                           fail("Couldn't open the sign-in page.");
                                           return S_OK;
                                       }
                                       ready(ctl);
                                       return S_OK;
                                   })
                                   .Get());
                    return S_OK;
                })
                .Get());
        if (FAILED(hr)) fail("The sign-in window needs the Microsoft Edge WebView2 Runtime.");
    }

    ~LoginWindow() { shutdown(); }

    void front() {
        if (!hwnd_) return;
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    }
    bool open() const { return hwnd_ != nullptr; }

private:
    Site site_;
    HWND hwnd_ = nullptr;
    const wchar_t* base_title() const {
        return site_ == Site::Discord ? L"Sign in to Discord" : site_ == Site::Spotify ? L"Sign in to Spotify" : L"Sign in to Roblox";
    }

    void check_cookie() {
        if (finished_ || !wv_) return;
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> cm;
        if (FAILED(wv_.As(&w2)) || FAILED(w2->get_CookieManager(&cm))) return;
        const wchar_t* site = site_ == Site::Roblox ? L"https://www.roblox.com" : L"https://open.spotify.com";
        const wchar_t* want = site_ == Site::Roblox ? L".ROBLOSECURITY" : L"sp_dc";
        cm->GetCookies(site,
                       Callback<ICoreWebView2GetCookiesCompletedHandler>(
                           [this, want](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                               if (FAILED(hr) || !list || finished_) return S_OK;
                               UINT n = 0;
                               list->get_Count(&n);
                               for (UINT i = 0; i < n; ++i) {
                                   ComPtr<ICoreWebView2Cookie> ck;
                                   if (FAILED(list->GetValueAtIndex(i, &ck))) continue;
                                   LPWSTR name = nullptr, val = nullptr;
                                   ck->get_Name(&name);
                                   ck->get_Value(&val);
                                   std::wstring nm = name ? name : L"", v = val ? val : L"";
                                   if (name) CoTaskMemFree(name);
                                   if (val) CoTaskMemFree(val);
                                   if (nm == want && v.size() > 20) {
                                       finished_ = true;
                                       token_ = narrow(v);
                                       PostMessageW(hwnd_, WM_APP + 7, 0, 0);
                                       break;
                                   }
                               }
                               return S_OK;
                           })
                           .Get());
    }
    ComPtr<ICoreWebView2Environment> env_;
    ComPtr<ICoreWebView2Controller> ctl_;
    ComPtr<ICoreWebView2> wv_;
    Done done_;
    bool finished_ = false;

    void ready(ICoreWebView2Controller* ctl) {
        ctl_ = ctl;
        ctl_->get_CoreWebView2(&wv_);
        if (ComPtr<ICoreWebView2Controller2> c2; SUCCEEDED(ctl_.As(&c2))) {
            if (site_ == Site::Discord) c2->put_DefaultBackgroundColor({255, 30, 31, 34});
            else if (site_ == Site::Roblox) c2->put_DefaultBackgroundColor({255, 35, 37, 39});
            else c2->put_DefaultBackgroundColor({255, 18, 18, 18});
        }
        ComPtr<ICoreWebView2Settings> st;
        if (SUCCEEDED(wv_->get_Settings(&st))) {
            st->put_AreDevToolsEnabled(FALSE);
            st->put_AreDefaultContextMenusEnabled(FALSE);
            st->put_IsStatusBarEnabled(FALSE);
            st->put_IsZoomControlEnabled(FALSE);
        }
        resize();
        EventRegistrationToken t;
        if (site_ == Site::Discord)
            wv_->AddWebResourceRequestedFilter(L"https://discord.com/api/*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL);
        if (site_ == Site::Discord) wv_->add_WebResourceRequested(
            Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                [this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
                    if (finished_) return S_OK;
                    ComPtr<ICoreWebView2WebResourceRequest> req;
                    ComPtr<ICoreWebView2HttpRequestHeaders> heads;
                    if (FAILED(args->get_Request(&req)) || FAILED(req->get_Headers(&heads))) return S_OK;
                    LPWSTR v = nullptr;
                    if (SUCCEEDED(heads->GetHeader(L"Authorization", &v)) && v) {
                        std::string tok = trim(narrow(v));
                        CoTaskMemFree(v);
                        if (tok.size() > 20 && tok.find(' ') == std::string::npos && tok != "undefined") {
                            finished_ = true;
                            PostMessageW(hwnd_, WM_APP + 7, 0, 0);
                            token_ = tok;
                        }
                    }
                    return S_OK;
                })
                .Get(),
            &t);
        wv_->add_NewWindowRequested(
            Callback<ICoreWebView2NewWindowRequestedEventHandler>(
                [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
                    LPWSTR uri = nullptr;
                    if (SUCCEEDED(args->get_Uri(&uri)) && uri) {
                        std::wstring u = uri;
                        CoTaskMemFree(uri);
                        if (u.rfind(L"https://", 0) == 0)
                            ShellExecuteW(nullptr, L"open", u.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                    }
                    args->put_Handled(TRUE);
                    return S_OK;
                })
                .Get(),
            &t);
        wv_->add_NavigationCompleted(
            Callback<ICoreWebView2NavigationCompletedEventHandler>(
                [this](ICoreWebView2* w, ICoreWebView2NavigationCompletedEventArgs* args) -> HRESULT {
                    BOOL ok = FALSE;
                    args->get_IsSuccess(&ok);
                    LPWSTR t = nullptr;
                    std::wstring title = base_title();
                    if (site_ != Site::Discord) check_cookie();
                    if (!ok) title += L": can't connect";
                    else if (SUCCEEDED(w->get_DocumentTitle(&t)) && t) {
                        if (*t) title += std::wstring(L" \x00B7 ") + t;
                        CoTaskMemFree(t);
                    }
                    if (hwnd_) SetWindowTextW(hwnd_, title.c_str());
                    return S_OK;
                })
                .Get(),
            &t);
        if (site_ == Site::Discord) wv_->Navigate(L"https://discord.com/login");
        else if (site_ == Site::Roblox) wv_->Navigate(L"https://www.roblox.com/login");
        else wv_->Navigate(L"https://accounts.spotify.com/login?continue=https%3A%2F%2Fopen.spotify.com%2F");
    }

    std::string token_;

    void resize() {
        if (!ctl_ || !hwnd_) return;
        RECT r{};
        GetClientRect(hwnd_, &r);
        ctl_->put_Bounds(r);
    }

    void fail(const std::string& msg) {
        if (finished_) return;
        finished_ = true;
        auto d = done_;
        if (hwnd_) DestroyWindow(hwnd_);
        if (d) d("", msg);
    }

    void shutdown() {
        if (ctl_) ctl_->Close();
        wv_.Reset();
        ctl_.Reset();
        env_.Reset();
        if (hwnd_) {
            SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

    static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
        }
        auto* self = reinterpret_cast<LoginWindow*>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!self) return DefWindowProcW(h, msg, wp, lp);
        switch (msg) {
        case WM_SIZE: self->resize(); return 0;
        case WM_APP + 7: {
            std::string tok = self->token_;
            auto d = self->done_;
            self->shutdown();
            if (d) d(tok, "");
            return 0;
        }
        case WM_CLOSE: {
            self->finished_ = true;
            auto d = self->done_;
            self->shutdown();
            if (d) d("", "");
            return 0;
        }
        case WM_DESTROY: self->hwnd_ = nullptr; return 0;
        }
        return DefWindowProcW(h, msg, wp, lp);
    }
};

void App::discord_login() {
    if (login_ && login_->open()) {
        login_->front();
        return;
    }
    login_ = std::make_shared<LoginWindow>(LoginWindow::Site::Discord, hwnd_, scale(), dark_,
                                           [this](const std::string& tok, const std::string& err) {
        post([this] { login_.reset(); });
        if (!err.empty()) {
            toast(err, glyph::WARN, 5000);
            return;
        }
        if (tok.empty()) return;
        v_dc.set(tok);
        cancel(profile_timer_);
        load_profile();
        toast("Signed in to Discord.", glyph::CHECK);
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    });
}

void App::spotify_login() {
    if (login_ && login_->open()) {
        login_->front();
        return;
    }
    login_ = std::make_shared<LoginWindow>(LoginWindow::Site::Spotify, hwnd_, scale(), dark_,
                                           [this](const std::string& sp, const std::string& err) {
        post([this] { login_.reset(); });
        if (!err.empty()) {
            toast(err, glyph::WARN, 5000);
            return;
        }
        if (sp.empty()) return;
        v_sp.set(sp);
        save_now();
        toast("Signed in to Spotify.", glyph::CHECK);
        run_detached([this] { finder.check(true); });
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    });
}

void App::roblox_login() {
    if (login_ && login_->open()) {
        login_->front();
        return;
    }
    login_ = std::make_shared<LoginWindow>(LoginWindow::Site::Roblox, hwnd_, scale(), dark_,
                                           [this](const std::string& ck, const std::string& err) {
        post([this] { login_.reset(); });
        if (!err.empty()) {
            toast(err, glyph::WARN, 5000);
            return;
        }
        if (ck.empty()) return;
        v_rb.set(ck);
        save_now();
        toast("Signed in to Roblox.", glyph::CHECK);
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    });
}

}
