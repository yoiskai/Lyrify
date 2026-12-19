#include "core/paths.h"

#include <windows.h>
#include <shlobj.h>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <mutex>

#include "core/app_info.h"
#include "core/json.h"
#include "core/text.h"
#include "core/timeutil.h"

namespace ly {

fs::path exe_path() {
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, static_cast<DWORD>(std::size(buf)));
    return fs::path(std::wstring(buf, n));
}

fs::path exe_dir() { return exe_path().parent_path(); }

static fs::path appdata_base() {
    if (const wchar_t* env = _wgetenv(L"APPDATA"); env && *env) return fs::path(env);
    PWSTR p = nullptr;
    fs::path out;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &p))) out = p;
    CoTaskMemFree(p);
    if (out.empty()) out = fs::temp_directory_path();
    return out;
}

fs::path downloads_folder(const std::wstring& suffix) {
    PWSTR p = nullptr;
    fs::path base;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Downloads, 0, nullptr, &p)) && p) base = p;
    if (p) CoTaskMemFree(p);
    if (base.empty()) base = data_dir();
    return base / (widen(APP_NAME) + suffix);
}

fs::path local_dir() {
    static std::once_flag once;
    static fs::path dir;
    std::call_once(once, [] {
        wchar_t buf[MAX_PATH * 2];
        DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", buf, MAX_PATH * 2);
        fs::path base = n ? fs::path(buf) : fs::temp_directory_path();
        dir = base / APP_NAME;
    });
    return dir;
}

fs::path data_dir() {
    static std::once_flag once;
    static fs::path dir;
    std::call_once(once, [] {
        fs::path base = appdata_base();
        dir = base / APP_NAME;
        std::error_code ec;
        fs::create_directories(dir, ec);
    });
    return dir;
}

fs::path config_path() { return data_dir() / "config.json"; }
fs::path stats_path() { return data_dir() / "stats.json"; }
fs::path servers_path() { return data_dir() / "servers.json"; }
fs::path lyrics_cache_path() { return data_dir() / "lyrics_cache.json"; }
fs::path profile_cache_path() { return data_dir() / "profile.json"; }
fs::path wrapped_path() { return data_dir() / "wrapped.json"; }
fs::path voice_path() { return data_dir() / "voice.json"; }
fs::path profiles_path() { return data_dir() / "profiles.json"; }
fs::path profile_img_dir() {
    fs::path p = data_dir() / "profile_img";
    std::error_code ec;
    fs::create_directories(p, ec);
    return p;
}
fs::path log_path() { return data_dir() / "yoizentra.log"; }

bool read_file(const fs::path& p, std::string& out) {
    FILE* f = _wfopen(p.c_str(), L"rb");
    if (!f) return false;
    out.clear();
    char buf[1 << 16];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

bool write_file(const fs::path& p, std::string_view data) {
    FILE* f = _wfopen(p.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (fclose(f) == 0) && ok;
    return ok;
}

bool write_atomic(const fs::path& p, std::string_view data) {
    fs::path tmp = p;
    tmp.replace_extension(".tmp");
    if (!write_file(tmp, data)) return false;
    return MoveFileExW(tmp.c_str(), p.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

void log_line(std::string_view text) {
    static std::mutex m;
    std::lock_guard lk(m);
    std::error_code ec;
    fs::path p = log_path();
    if (fs::exists(p, ec) && fs::file_size(p, ec) > 512 * 1024) fs::remove(p, ec);
    FILE* f = _wfopen(p.c_str(), L"ab");
    if (!f) return;
    std::string line = local_time_str("%Y-%m-%d %H:%M:%S ") + std::string(text) + "\r\n";
    fwrite(line.data(), 1, line.size(), f);
    fclose(f);
}

}
