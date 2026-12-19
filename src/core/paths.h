#pragma once
#include <filesystem>
#include <string>
#include <string_view>

namespace ly {

namespace fs = std::filesystem;

fs::path exe_path();
fs::path exe_dir();
fs::path data_dir();
fs::path config_path();
fs::path stats_path();
fs::path servers_path();
fs::path lyrics_cache_path();
fs::path profile_cache_path();
fs::path wrapped_path();
fs::path voice_path();
fs::path profiles_path();
fs::path profile_img_dir();
fs::path log_path();

bool read_file(const fs::path& p, std::string& out);
bool write_file(const fs::path& p, std::string_view data);
bool write_atomic(const fs::path& p, std::string_view data);
fs::path downloads_folder(const std::wstring& suffix);
fs::path local_dir();
void log_line(std::string_view text);

}
