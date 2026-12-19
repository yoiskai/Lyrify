#include "core/sync.h"

#include <windows.h>

#include <string>

namespace ly {

void name_thread(const char* name) {
    std::wstring w = L"Yoizentra ";
    for (const char* p = name; *p; ++p) w += static_cast<wchar_t>(static_cast<unsigned char>(*p));
    SetThreadDescription(GetCurrentThread(), w.c_str());
}

}
