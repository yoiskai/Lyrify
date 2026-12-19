#pragma once
#include <string>

namespace ly::platform {

bool get_autostart();
void set_autostart(bool on);

bool claim_instance(int wait_ms = 0);
unsigned show_request_message();

void allow_dark_menus(bool dark);
void open_folder(const std::wstring& path);
void open_url(const std::wstring& url);
void set_window_blur(void* hwnd, bool on, bool blur = true);

}
