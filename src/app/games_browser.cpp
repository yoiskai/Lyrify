#include "app/games_browser.h"
#include "core/base64.h"

#include <dwmapi.h>
#include <wrl.h>

#include <WebView2.h>

#include <cstdlib>
#include <filesystem>

#include "core/text.h"
#include "games/free_games.h"

namespace ly::app {

using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

namespace {
constexpr UINT_PTR T_JOB = 1, T_POLL = 2, T_IDLE = 3, T_QUIET = 4;
constexpr UINT WM_LOADED = WM_APP + 21;

std::filesystem::path profile_dir(const std::wstring& name) {
    return local_dir() / name;
}

using Store = GamesBrowser::Store;
const wchar_t* session_uri(Store s) {
    return s == Store::Steam ? L"https://store.steampowered.com"
           : s == Store::Epic ? L"https://store.epicgames.com"
           : s == Store::Facebook ? L"https://www.facebook.com"
                              : L"https://www.tiktok.com";
}
const char* session_name(Store s) {
    return s == Store::Steam ? "steamLoginSecure" : s == Store::Epic ? "EPIC_EG1" : s == Store::Facebook ? "xs" : "sessionid";
}
const char* store_tag(Store s) {
    return s == Store::Steam ? "steam" : s == Store::Epic ? "epic" : s == Store::Facebook ? "facebook" : "tiktok";
}
const wchar_t* login_title(Store s) {
    return s == Store::Steam ? L"Sign in to Steam" : s == Store::Epic ? L"Sign in to Epic Games"
         : s == Store::Facebook ? L"Sign in to Facebook" : L"Sign in to TikTok";
}
bool quiet() { return std::getenv("YOIZENTRA_NOACTIVATE") != nullptr; }
}

struct GamesBrowser::Wv {
    ComPtr<ICoreWebView2Environment> env;
    ComPtr<ICoreWebView2Controller> ctl;
    ComPtr<ICoreWebView2> wv;
};

GamesBrowser::GamesBrowser(HWND owner, float scale, bool dark, std::wstring profile, std::wstring title)
    : owner_(owner), profile_(std::move(profile)), title_(std::move(title)), scale_(scale), dark_(dark) {}

GamesBrowser::~GamesBrowser() {
    jobs_.clear();
    cur_.reset();
    close_browser();
    if (hwnd_) {
        SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
}

void GamesBrowser::ensure(std::function<void()> then) {
    KillTimer(hwnd_, T_IDLE);
    if (wv_ && wv_->wv) {
        then();
        return;
    }
    ready_q_.push_back(std::move(then));
    if (!starting_) start_browser();
}

void GamesBrowser::start_browser() {
    starting_ = true;
    HINSTANCE inst = GetModuleHandleW(nullptr);
    if (!hwnd_) {
        WNDCLASSEXW wc{sizeof wc};
        if (!GetClassInfoExW(inst, L"YoizentraGames", &wc)) {
            wc = {sizeof wc};
            wc.lpfnWndProc = &GamesBrowser::proc;
            wc.hInstance = inst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1));
            wc.hbrBackground = CreateSolidBrush(RGB(18, 18, 18));
            wc.lpszClassName = L"YoizentraGames";
            RegisterClassExW(&wc);
        }
        int w = static_cast<int>(size_w_ * scale_), h = static_cast<int>(size_h_ * scale_);
        RECT o{};
        GetWindowRect(owner_, &o);
        int x = (o.left + o.right - w) / 2, y = std::max<int>(0, (o.top + o.bottom - h) / 2);
        home_ = {x, y, x + w, y + h};
        hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"YoizentraGames", title_.c_str(), WS_OVERLAPPEDWINDOW,
                                -32000, -32000, w, h, owner_, nullptr, inst, this);
        BOOL d = dark_ ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20  , &d, sizeof d);
    }
    SetEnvironmentVariableW(L"WEBVIEW2_ADDITIONAL_BROWSER_ARGUMENTS",
                            L"--disable-background-timer-throttling --disable-renderer-backgrounding "
                            L"--disable-backgrounding-occluded-windows "
                            L"--disable-features=CalculateNativeWinOcclusion,IntensiveWakeUpThrottling");
    if (!visible_) park();
    std::error_code ec;
    auto dir = profile_dir(profile_);
    std::filesystem::create_directories(dir, ec);
    wv_ = std::make_unique<Wv>();
    HWND hw = hwnd_;
    HRESULT hr = CreateCoreWebView2EnvironmentWithOptions(
        nullptr, dir.c_str(), nullptr,
        Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
            [this, hw](HRESULT res, ICoreWebView2Environment* env) -> HRESULT {
                if (!IsWindow(hw) || !wv_) return S_OK;
                if (FAILED(res) || !env) {
                    starting_ = false;
                    ready_q_.clear();
                    if (cur_) finish("Yoizentra needs the Microsoft Edge WebView2 Runtime for this.");
                    return S_OK;
                }
                wv_->env = env;
                env->CreateCoreWebView2Controller(
                    hw, Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                            [this, hw](HRESULT r2, ICoreWebView2Controller* ctl) -> HRESULT {
                                if (!IsWindow(hw) || !wv_) return S_OK;
                                starting_ = false;
                                if (FAILED(r2) || !ctl) {
                                    ready_q_.clear();
                                    if (cur_) finish("Couldn't start the browser.");
                                    return S_OK;
                                }
                                wv_->ctl = ctl;
                                ctl->get_CoreWebView2(&wv_->wv);
                                if (ComPtr<ICoreWebView2Controller2> c2; SUCCEEDED(wv_->ctl.As(&c2)))
                                    c2->put_DefaultBackgroundColor({255, 18, 18, 18});
                                ctl->put_IsVisible(TRUE);
                                if (ComPtr<ICoreWebView2_8> w8; SUCCEEDED(wv_->wv.As(&w8))) w8->put_IsMuted(TRUE);
                                ComPtr<ICoreWebView2Settings> st;
                                if (SUCCEEDED(wv_->wv->get_Settings(&st))) {
                                    st->put_AreDevToolsEnabled(FALSE);
                                    st->put_IsStatusBarEnabled(FALSE);
                                    st->put_IsZoomControlEnabled(FALSE);
                                }
                                resize();
                                EventRegistrationToken t;
                                wv_->wv->add_NavigationCompleted(
                                    Callback<ICoreWebView2NavigationCompletedEventHandler>(
                                        [this](ICoreWebView2* w, ICoreWebView2NavigationCompletedEventArgs*) -> HRESULT {
                                            LPWSTR title = nullptr;
                                            if (visible_ && SUCCEEDED(w->get_DocumentTitle(&title)) && title) {
                                                std::wstring tt = shown_title_.empty() ? title_ + L" \x00B7 " + title : shown_title_;
                                                SetWindowTextW(hwnd_, tt.c_str());
                                            }
                                            if (title) CoTaskMemFree(title);
                                            PostMessageW(hwnd_, WM_LOADED, 0, 0);
                                            return S_OK;
                                        })
                                        .Get(),
                                    &t);
                                wv_->wv->add_WebMessageReceived(
                                    Callback<ICoreWebView2WebMessageReceivedEventHandler>(
                                        [this](ICoreWebView2*, ICoreWebView2WebMessageReceivedEventArgs* a) -> HRESULT {
                                            LPWSTR s = nullptr;
                                            if (SUCCEEDED(a->TryGetWebMessageAsString(&s)) && s) {
                                                std::wstring text = s;
                                                CoTaskMemFree(s);
                                                on_message(text);
                                            }
                                            return S_OK;
                                        })
                                        .Get(),
                                    &t);
                                if (ComPtr<ICoreWebView2_4> w4; SUCCEEDED(wv_->wv.As(&w4)))
                                    w4->add_FrameCreated(
                                        Callback<ICoreWebView2FrameCreatedEventHandler>(
                                            [this](ICoreWebView2*, ICoreWebView2FrameCreatedEventArgs* a) -> HRESULT {
                                                ComPtr<ICoreWebView2Frame> f;
                                                ComPtr<ICoreWebView2Frame2> f2;
                                                if (FAILED(a->get_Frame(&f)) || FAILED(f.As(&f2))) return S_OK;
                                                EventRegistrationToken ft;
                                                f2->add_DOMContentLoaded(
                                                    Callback<ICoreWebView2FrameDOMContentLoadedEventHandler>(
                                                        [this](ICoreWebView2Frame* fr, ICoreWebView2DOMContentLoadedEventArgs*) -> HRESULT {
                                                            inject_frame(fr);
                                                            return S_OK;
                                                        })
                                                        .Get(),
                                                    &ft);
                                                f2->add_WebMessageReceived(
                                                    Callback<ICoreWebView2FrameWebMessageReceivedEventHandler>(
                                                        [this](ICoreWebView2Frame*, ICoreWebView2WebMessageReceivedEventArgs* m) -> HRESULT {
                                                            LPWSTR s = nullptr;
                                                            if (SUCCEEDED(m->TryGetWebMessageAsString(&s)) && s) {
                                                                std::wstring text = s;
                                                                CoTaskMemFree(s);
                                                                HWND h = hwnd_;
                                                                auto* copy = new std::wstring(std::move(text));
                                                                if (!h || !PostMessageW(h, WM_APP + 7, 0, reinterpret_cast<LPARAM>(copy)))
                                                                    delete copy;
                                                            }
                                                            return S_OK;
                                                        })
                                                        .Get(),
                                                    &ft);
                                                return S_OK;
                                            })
                                            .Get(),
                                        &t);
                                for (auto ctx : {COREWEBVIEW2_WEB_RESOURCE_CONTEXT_IMAGE, COREWEBVIEW2_WEB_RESOURCE_CONTEXT_MEDIA,
                                                 COREWEBVIEW2_WEB_RESOURCE_CONTEXT_FONT})
                                    wv_->wv->AddWebResourceRequestedFilter(L"*", ctx);
                                wv_->wv->add_WebResourceRequested(
                                    Callback<ICoreWebView2WebResourceRequestedEventHandler>(
                                        [this](ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* a) -> HRESULT {
                                            if (!lite_ || visible_ || !wv_ || !wv_->env) return S_OK;
                                            ComPtr<ICoreWebView2WebResourceResponse> resp;
                                            if (SUCCEEDED(wv_->env->CreateWebResourceResponse(nullptr, 204, L"No Content", L"", &resp))) {
                                                a->put_Response(resp.Get());
                                                ++blocked_;
                                            }
                                            return S_OK;
                                        })
                                        .Get(),
                                    &t);
                                auto q = std::move(ready_q_);
                                ready_q_.clear();
                                for (auto& f : q) f();
                                return S_OK;
                            })
                            .Get());
                return S_OK;
            })
            .Get());
    if (FAILED(hr)) {
        starting_ = false;
        ready_q_.clear();
        if (cur_) finish("Yoizentra needs the Microsoft Edge WebView2 Runtime for this.");
    }
}

void GamesBrowser::close_browser() {
    if (wv_) {
        if (wv_->ctl) wv_->ctl->Close();
        wv_.reset();
    }
    starting_ = false;
}

void GamesBrowser::resize() {
    if (!wv_ || !wv_->ctl || !hwnd_) return;
    RECT r{};
    GetClientRect(hwnd_, &r);
    if (r.right - r.left < 50) r = {0, 0, static_cast<LONG>(size_w_ * scale_), static_cast<LONG>(size_h_ * scale_)};
    wv_->ctl->put_Bounds(r);
}

void GamesBrowser::park() {
    if (!hwnd_) return;
    ShowWindow(hwnd_, SW_HIDE);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE);
    SetWindowPos(hwnd_, nullptr, -32000, -32000, home_.right - home_.left, home_.bottom - home_.top,
                 SWP_NOACTIVATE | SWP_NOZORDER | SWP_NOOWNERZORDER | SWP_SHOWWINDOW | SWP_FRAMECHANGED);
}

void GamesBrowser::reveal(const std::wstring& title, bool activate) {
    if (!hwnd_) return;
    visible_ = true;
    shown_title_ = title;
    ShowWindow(hwnd_, SW_HIDE);
    SetWindowLongPtrW(hwnd_, GWL_EXSTYLE, GetWindowLongPtrW(hwnd_, GWL_EXSTYLE) & ~(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE));
    SetWindowPos(hwnd_, HWND_TOP, home_.left, home_.top, home_.right - home_.left, home_.bottom - home_.top,
                 SWP_NOACTIVATE | SWP_FRAMECHANGED);
    SetWindowTextW(hwnd_, title.c_str());
    ShowWindow(hwnd_, activate && !quiet() ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (lite_ && blocked_ > 0 && wv_ && wv_->wv) {
        blocked_ = 0;
        wv_->wv->Reload();
    }
    if (activate && !quiet()) SetForegroundWindow(hwnd_);
    else {
        FLASHWINFO fi{sizeof fi, hwnd_, FLASHW_TRAY | FLASHW_TIMERNOFG, 0, 0};
        FlashWindowEx(&fi);
    }
    resize();
}

void GamesBrowser::conceal() {
    visible_ = false;
    shown_title_.clear();
    if (!hwnd_) return;
    if (wv_) park();
    else ShowWindow(hwnd_, SW_HIDE);
}

void GamesBrowser::job(const std::wstring& url, const std::string& script, int timeout_ms, OnMsg on_msg, Done done,
                       int quiet_ms) {
    auto j = std::make_shared<Job>();
    j->quiet_ms = quiet_ms;
    j->id = next_id_++;
    j->url = url;
    j->script = script;
    j->timeout_ms = timeout_ms;
    j->on_msg = std::move(on_msg);
    j->done = std::move(done);
    jobs_.push_back(j);
    pump();
}

void GamesBrowser::sign_in(Store s, Done done) {
    if (cur_ && cur_->login) {
        reveal(login_title(s), true);
        return;
    }
    auto j = std::make_shared<Job>();
    j->id = next_id_++;
    j->login = true;
    j->store = s;
    j->url = s == Store::Steam  ? L"https://store.steampowered.com/login/?redir=&redir_ssl=1"
             : s == Store::Epic ? L"https://www.epicgames.com/id/login?redirectUrl=https%3A%2F%2Fstore.epicgames.com%2Fen-US%2F"
             : s == Store::Facebook ? L"https://www.facebook.com/login/?next=https%3A%2F%2Fwww.facebook.com%2Fmessages%2F"
                                : L"https://www.tiktok.com/login?redirect_url=https%3A%2F%2Fwww.tiktok.com%2F";
    j->done = std::move(done);
    jobs_.push_front(j);
    pump();
}

void GamesBrowser::pump() {
    if (cur_ || jobs_.empty()) return;
    cur_ = jobs_.front();
    jobs_.pop_front();
    auto j = cur_;
    ensure([this, j] {
        if (cur_ != j) return;
        if (j->login) {
            reveal(login_title(j->store), true);
            SetTimer(hwnd_, T_POLL, 1500, nullptr);
        } else if (j->timeout_ms > 0) {
            SetTimer(hwnd_, T_JOB, j->timeout_ms, nullptr);
        }
        if (!j->login && j->quiet_ms > 0) SetTimer(hwnd_, T_QUIET, j->quiet_ms, nullptr);
        blocked_ = 0;
        wv_->wv->Navigate(j->url.c_str());
    });
}

void GamesBrowser::finish(const std::string& err) {
    auto j = cur_;
    cur_.reset();
    if (hwnd_) {
        KillTimer(hwnd_, T_JOB);
        KillTimer(hwnd_, T_POLL);
        KillTimer(hwnd_, T_QUIET);
    }
    if (j && (j->login || visible_)) conceal();
    if (j && j->login && wv_ && wv_->wv) wv_->wv->Navigate(L"about:blank");
    if (j && j->done) j->done(err);
    if (!cur_) pump();
    if (!busy() && hwnd_) SetTimer(hwnd_, T_IDLE, 180000, nullptr);
}

void GamesBrowser::stop_all() {
    jobs_.clear();
    cur_.reset();
    close_browser();
}

void GamesBrowser::cancel() {
    if (!cur_ || cur_->login) return;
    if (wv_ && wv_->wv) wv_->wv->Navigate(L"about:blank");
    finish("stopped");
}

void GamesBrowser::on_loaded() {
    auto j = cur_;
    if (!j || !wv_ || !wv_->wv) return;
    if (j->login) {
        check_login();
        return;
    }
    if (j->script.empty()) return;
    LPWSTR src = nullptr;
    std::wstring at;
    if (SUCCEEDED(wv_->wv->get_Source(&src)) && src) {
        at = src;
        CoTaskMemFree(src);
    }
    if (at.empty() || at.rfind(L"about:", 0) == 0) return;
    wv_->wv->ExecuteScript(widen(wrap(*j)).c_str(), nullptr);
}

std::string GamesBrowser::wrap(const Job& j) const {
    return "(async()=>{const T=" + std::to_string(j.id) +
           ";if(window.__lyJob===T)return;window.__lyJob=T;"
           "const send=o=>{o.task=T;try{window.chrome.webview.postMessage(JSON.stringify(o));}catch(e){}};"
           "const sleep=ms=>new Promise(r=>setTimeout(r,ms));"
           "try{" + j.script + "\n}catch(e){send({state:'error',error:String((e&&e.message)||e)});}})();";
}

void GamesBrowser::inject_frame(ICoreWebView2Frame* f) {
    auto j = cur_;
    if (!j || j->login || j->script.empty() || !f) return;
    ComPtr<ICoreWebView2Frame> fr(f);
    ComPtr<ICoreWebView2Frame2> f2;
    if (SUCCEEDED(fr.As(&f2))) f2->ExecuteScript(widen(wrap(*j)).c_str(), nullptr);
}

void GamesBrowser::extend(int ms) {
    if (cur_ && hwnd_) SetTimer(hwnd_, T_JOB, ms, nullptr);
}

void GamesBrowser::on_message(const std::wstring& text) {
    auto j = cur_;
    if (!j || j->login) return;
    Json m;
    if (!Json::try_parse(narrow(text), m) || m["task"].as_int() != j->id) return;
    if (j->quiet_ms > 0 && hwnd_) SetTimer(hwnd_, T_QUIET, j->quiet_ms, nullptr);
    if (j->on_msg && j->on_msg(m) && cur_ == j) finish("");
}

void GamesBrowser::cookies(const std::wstring& uri, std::function<void(std::map<std::string, std::string>)> fn) {
    ComPtr<ICoreWebView2_2> w2;
    ComPtr<ICoreWebView2CookieManager> cm;
    if (!wv_ || !wv_->wv || FAILED(wv_->wv.As(&w2)) || FAILED(w2->get_CookieManager(&cm))) {
        fn({});
        return;
    }
    cm->GetCookies(uri.c_str(), Callback<ICoreWebView2GetCookiesCompletedHandler>(
                                    [fn](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                                        std::map<std::string, std::string> out;
                                        UINT n = 0;
                                        if (SUCCEEDED(hr) && list) list->get_Count(&n);
                                        for (UINT i = 0; i < n; ++i) {
                                            ComPtr<ICoreWebView2Cookie> ck;
                                            if (FAILED(list->GetValueAtIndex(i, &ck))) continue;
                                            LPWSTR name = nullptr, val = nullptr;
                                            ck->get_Name(&name);
                                            ck->get_Value(&val);
                                            if (name) out[narrow(name)] = val ? narrow(val) : "";
                                            if (name) CoTaskMemFree(name);
                                            if (val) CoTaskMemFree(val);
                                        }
                                        fn(out);
                                        return S_OK;
                                    })
                                    .Get());
}

void GamesBrowser::check_login() {
    auto j = cur_;
    if (!j || !j->login || !wv_ || !wv_->wv) return;
    Store s = j->store;
    std::wstring low;
    LPWSTR src = nullptr;
    if (SUCCEEDED(wv_->wv->get_Source(&src)) && src) {
        low = src;
        CoTaskMemFree(src);
    }
    for (auto& ch : low) ch = static_cast<wchar_t>(towlower(ch));
    bool on_login = s == Store::Steam  ? low.find(L"/login") != std::wstring::npos
                    : s == Store::Epic ? low.find(L"/id/") != std::wstring::npos || low.find(L"login") != std::wstring::npos
                                       : low.find(L"/login") != std::wstring::npos || low.find(L"/signup") != std::wstring::npos;
    if (on_login) j->saw_login = true;
    bool on_store = s == Store::Steam  ? low.rfind(L"https://store.steampowered.com/", 0) == 0
                    : s == Store::Epic ? low.rfind(L"https://store.epicgames.com/", 0) == 0 ||
                                             low.rfind(L"https://www.epicgames.com/store", 0) == 0 ||
                                             low.rfind(L"https://www.epicgames.com/account", 0) == 0
                                       : false;
    bool left_login = j->saw_login && on_store && !on_login;
    const wchar_t* uris[] = {session_uri(s), s == Store::Steam  ? L"https://steamcommunity.com"
                                             : s == Store::Epic ? L"https://www.epicgames.com"
                                             : s == Store::Facebook ? L"https://www.messenger.com"
                                                                : L"https://m.tiktok.com"};
    auto names = std::make_shared<std::map<std::string, std::string>>();
    auto left = std::make_shared<int>(2);
    for (auto* uri : uris)
        cookies(uri, [this, j, s, names, left, left_login](std::map<std::string, std::string> ck) {
            names->insert(ck.begin(), ck.end());
            if (--*left > 0 || cur_ != j) return;
            std::string list;
            for (auto& [k, v] : *names) list += k + " ";
            if (list != j->cookie_names) {
                j->cookie_names = list;
                log_line(std::string("games: sign-in ") + store_tag(s) + " cookies: " + list);
            }
            auto has = [&](const char* n) {
                auto it = names->find(n);
                return it != names->end() && it->second.size() > 20;
            };
            bool in = s == Store::Steam  ? has("steamLoginSecure")
                      : s == Store::Epic ? has("EPIC_EG1") || has("EPIC_BEARER_TOKEN") || has("EPIC_SSO_RM") || has("EPIC_SSO")
                      : s == Store::Facebook ? has("xs") && names->count("c_user") && !(*names)["c_user"].empty()
                                         : has("sessionid") || has("sessionid_ss") || has("sid_tt");
            if (in || left_login) finish("");
        });
}

void GamesBrowser::session(Store s, std::function<void(const std::string&)> fn) {
    ensure([this, s, fn] {
        cookies(session_uri(s), [this, s, fn](std::map<std::string, std::string> ck) {
            auto it = ck.find(session_name(s));
            if ((it == ck.end() || it->second.empty()) && s == Store::Epic) it = ck.find("EPIC_BEARER_TOKEN");
            if ((it == ck.end() || it->second.empty()) && s == Store::TikTok) it = ck.find("sessionid_ss");
            fn(it == ck.end() ? std::string() : it->second);
            if (!busy() && hwnd_) SetTimer(hwnd_, T_IDLE, 180000, nullptr);
        });
    });
}

void GamesBrowser::import_session(Store s, const std::string& value, std::function<void(bool)> done) {
    ensure([this, s, value, done] {
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> cm;
        if (!wv_ || !wv_->wv || FAILED(wv_->wv.As(&w2)) || FAILED(w2->get_CookieManager(&cm))) {
            done(false);
            return;
        }
        struct Spot {
            const wchar_t *name, *domain;
        };
        std::wstring v = widen(value), user;
        std::vector<Spot> spots;
        if (s == Store::Steam)
            spots = {{L"steamLoginSecure", L"store.steampowered.com"}, {L"steamLoginSecure", L"steamcommunity.com"},
                     {L"steamLoginSecure", L"checkout.steampowered.com"}, {L"steamLoginSecure", L"help.steampowered.com"}};
        else if (s == Store::Epic)
            spots = {{L"EPIC_EG1", L".epicgames.com"}};
        else if (s == Store::Facebook)
{
            size_t bar = v.find(L'|');
            if (bar == std::wstring::npos || bar == 0 || bar + 1 >= v.size() ||
                v.find_first_not_of(L"0123456789") != bar) {
                done(false);
                return;
            }
            user = v.substr(0, bar);
            v = v.substr(bar + 1);
            spots = {{L"c_user", L".facebook.com"}, {L"xs", L".facebook.com"}};
        }
        else
            spots = {{L"sessionid", L".tiktok.com"}, {L"sessionid_ss", L".tiktok.com"}};
        double year = static_cast<double>(time(nullptr)) + 365.0 * 24 * 3600;
        for (auto& sp : spots) {
            ComPtr<ICoreWebView2Cookie> ck;
            if (FAILED(cm->CreateCookie(sp.name, std::wcscmp(sp.name, L"c_user") == 0 ? user.c_str() : v.c_str(), sp.domain, L"/", &ck)) || !ck) continue;
            ck->put_IsSecure(TRUE);
            ck->put_IsHttpOnly(std::wcscmp(sp.name, L"c_user") != 0);
            ck->put_Expires(year);
            if (s == Store::TikTok) ck->put_SameSite(COREWEBVIEW2_COOKIE_SAME_SITE_KIND_NONE);
            cm->AddOrUpdateCookie(ck.Get());
        }
        session(s, [done](const std::string& got) { done(!got.empty()); });
    });
}

void GamesBrowser::sign_out(Store s, std::function<void()> done) {
    ensure([this, s, done] {
        ComPtr<ICoreWebView2_2> w2;
        ComPtr<ICoreWebView2CookieManager> cm;
        if (wv_ && wv_->wv && SUCCEEDED(wv_->wv.As(&w2)) && SUCCEEDED(w2->get_CookieManager(&cm))) {
            const wchar_t* steam[] = {L"https://store.steampowered.com", L"https://login.steampowered.com",
                                      L"https://steamcommunity.com", L"https://help.steampowered.com",
                                      L"https://checkout.steampowered.com"};
            const wchar_t* epic[] = {L"https://www.epicgames.com", L"https://store.epicgames.com",
                                     L"https://epicgames.com", L"https://accounts.epicgames.com"};
            auto wipe = [cm](const wchar_t* uri) {
                cm->GetCookies(uri, Callback<ICoreWebView2GetCookiesCompletedHandler>(
                                        [cm](HRESULT hr, ICoreWebView2CookieList* list) -> HRESULT {
                                            UINT n = 0;
                                            if (SUCCEEDED(hr) && list) list->get_Count(&n);
                                            for (UINT i = 0; i < n; ++i) {
                                                ComPtr<ICoreWebView2Cookie> ck;
                                                if (SUCCEEDED(list->GetValueAtIndex(i, &ck))) cm->DeleteCookie(ck.Get());
                                            }
                                            return S_OK;
                                        })
                                        .Get());
            };
            const wchar_t* tiktok[] = {L"https://www.tiktok.com", L"https://tiktok.com", L"https://m.tiktok.com",
                                       L"https://www.tiktokv.com"};
            const wchar_t* facebook[] = {L"https://www.facebook.com", L"https://facebook.com", L"https://m.facebook.com",
                                         L"https://www.messenger.com"};
            if (s == Store::Steam)
                for (auto* u : steam) wipe(u);
            else if (s == Store::Epic)
                for (auto* u : epic) wipe(u);
            else if (s == Store::Facebook)
                for (auto* u : facebook) wipe(u);
            else
                for (auto* u : tiktok) wipe(u);
        }
        if (done) done();
        if (!busy() && hwnd_) SetTimer(hwnd_, T_IDLE, 180000, nullptr);
    });
}

void GamesBrowser::cookie_header(const std::wstring& uri, std::function<void(const std::string&)> fn) {
    ensure([this, uri, fn] {
        cookies(uri, [this, fn](std::map<std::string, std::string> ck) {
            std::string h;
            for (auto& [k, v] : ck) h += (h.empty() ? "" : "; ") + k + "=" + v;
            fn(h);
            if (!busy() && hwnd_) SetTimer(hwnd_, T_IDLE, 180000, nullptr);
        });
    });
}

void GamesBrowser::type_text(const std::string& text, bool enter) {
    if (!wv_ || !wv_->wv) return;
    Json p = Json::object();
    p["text"] = text;
    wv_->wv->CallDevToolsProtocolMethod(L"Input.insertText", widen(p.dump()).c_str(), nullptr);
    if (!enter) return;
    for (const char* type : {"keyDown", "keyUp"}) {
        Json k = Json::object();
        k["type"] = type;
        k["key"] = "Enter";
        k["code"] = "Enter";
        k["windowsVirtualKeyCode"] = 13;
        k["nativeVirtualKeyCode"] = 13;
        if (std::string(type) == "keyDown") k["text"] = "\r";
        wv_->wv->CallDevToolsProtocolMethod(L"Input.dispatchKeyEvent", widen(k.dump()).c_str(), nullptr);
    }
}

void GamesBrowser::type_keys(const std::string& text) {
    if (!wv_ || !wv_->wv) return;
    for (char ch : text) {
        std::string c(1, ch);
        int vk = (ch >= '0' && ch <= '9') ? ch : (ch >= 'a' && ch <= 'z') ? ch - 32 : ch;
        for (const char* type : {"keyDown", "keyUp"}) {
            Json k = Json::object();
            k["type"] = type;
            k["key"] = c;
            k["code"] = (ch >= '0' && ch <= '9') ? "Digit" + c : "Key" + std::string(1, static_cast<char>(vk));
            k["windowsVirtualKeyCode"] = vk;
            k["nativeVirtualKeyCode"] = vk;
            if (std::string(type) == "keyDown") k["text"] = c;
            wv_->wv->CallDevToolsProtocolMethod(L"Input.dispatchKeyEvent", widen(k.dump()).c_str(), nullptr);
        }
    }
}

void GamesBrowser::click_at(double x, double y) {
    if (!wv_ || !wv_->wv) return;
    for (const char* type : {"mouseMoved", "mousePressed", "mouseReleased"}) {
        Json k = Json::object();
        k["type"] = type;
        k["x"] = x;
        k["y"] = y;
        k["button"] = std::string(type) == "mouseMoved" ? "none" : "left";
        k["buttons"] = std::string(type) == "mousePressed" ? 1 : 0;
        k["clickCount"] = std::string(type) == "mouseMoved" ? 0 : 1;
        k["pointerType"] = "mouse";
        wv_->wv->CallDevToolsProtocolMethod(L"Input.dispatchMouseEvent", widen(k.dump()).c_str(), nullptr);
    }
}

void GamesBrowser::snap(double x, double y, double w, double h, std::function<void(std::string)> done) {
    if (!wv_ || !wv_->wv) return done({});
    Json clip = Json::object();
    clip["x"] = x;
    clip["y"] = y;
    clip["width"] = w;
    clip["height"] = h;
    clip["scale"] = 2.0;
    Json a = Json::object();
    a["format"] = "png";
    a["clip"] = clip;
    a["captureBeyondViewport"] = false;
    HRESULT hr = wv_->wv->CallDevToolsProtocolMethod(
        L"Page.captureScreenshot", widen(a.dump()).c_str(),
        Callback<ICoreWebView2CallDevToolsProtocolMethodCompletedHandler>(
            [done](HRESULT err, LPCWSTR json) -> HRESULT {
                std::string png;
                if (SUCCEEDED(err) && json) {
                    try {
                        png = base64_decode(Json::parse(narrow(json))["data"].str());
                    } catch (...) {
                    }
                }
                done(png);
                return S_OK;
            })
            .Get());
    if (FAILED(hr)) done({});
}

LRESULT CALLBACK GamesBrowser::proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(h, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* self = reinterpret_cast<GamesBrowser*>(GetWindowLongPtrW(h, GWLP_USERDATA));
    if (!self) return DefWindowProcW(h, msg, wp, lp);
    switch (msg) {
    case WM_SIZE: self->resize(); return 0;
    case WM_LOADED: self->on_loaded(); return 0;
    case WM_APP + 7: {
        std::unique_ptr<std::wstring> t(reinterpret_cast<std::wstring*>(lp));
        self->on_message(*t);
        return 0;
    }
    case WM_TIMER:
        if (wp == T_JOB) {
            KillTimer(h, T_JOB);
            if (self->cur_ && !self->cur_->login) self->finish("timeout");
        } else if (wp == T_QUIET) {
            KillTimer(h, T_QUIET);
            if (self->cur_ && !self->cur_->login) self->finish("stuck");
        } else if (wp == T_POLL) {
            self->check_login();
        } else if (wp == T_IDLE) {
            KillTimer(h, T_IDLE);
            if (!self->busy() && !self->visible_) {
                self->close_browser();
                ShowWindow(h, SW_HIDE);
            }
        }
        return 0;
    case WM_CLOSE:
        if (self->cur_ && (self->cur_->login || self->visible_)) {
            if (!self->cur_->login && self->wv_ && self->wv_->wv) self->wv_->wv->Navigate(L"about:blank");
            self->finish("closed");
        } else self->conceal();
        return 0;
    case WM_DESTROY: self->hwnd_ = nullptr; return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

}
