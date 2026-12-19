#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <cstdio>
#include <cstdlib>
#include <exception>
#include <string>

#include "app/app.h"
#include "core/paths.h"
#include "core/timeutil.h"
#include "platform/win.h"

using namespace ly;

static void write_error(const std::string& text) {
    try {
        auto path = data_dir() / "error.log";
        std::error_code ec;
        if (std::filesystem::file_size(path, ec) > 512000) std::filesystem::remove(path, ec);
        std::string line = "\n[" + local_time_str("%Y-%m-%d %H:%M:%S") + "] " + text + "\n";
        FILE* f = _wfopen(path.c_str(), L"ab");
        if (f) {
            fwrite(line.data(), 1, line.size(), f);
            fclose(f);
        }
    } catch (...) {
    }
}

static LONG WINAPI on_crash(EXCEPTION_POINTERS* ep) {
    char buf[128];
    std::snprintf(buf, sizeof buf, "crash: exception 0x%08lX at %p", ep->ExceptionRecord->ExceptionCode,
                  ep->ExceptionRecord->ExceptionAddress);
    write_error(buf);
    return EXCEPTION_CONTINUE_SEARCH;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(on_crash);
    std::set_terminate([] {
        try {
            if (auto e = std::current_exception()) std::rethrow_exception(e);
        } catch (const std::exception& ex) {
            write_error(std::string("unhandled error: ") + ex.what());
        } catch (...) {
            write_error("unhandled error");
        }
        std::abort();
    });
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    SetCurrentProcessExplicitAppUserModelID(L"Yoizentra.App");
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    bool tray = false, updated = false;
    int argc = 0;
    if (LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc)) {
        for (int i = 1; i < argc; ++i)
            if (std::wstring(argv[i]) == L"--tray") tray = true;
            else if (std::wstring(argv[i]) == L"--updated") updated = true;
        LocalFree(argv);
    }
    if (!std::getenv("YOIZENTRA_NOACTIVATE") && !platform::claim_instance(updated ? 15000 : 0)) return 0;

    int code = 0;
    try {
        app::App a(tray);
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        code = static_cast<int>(msg.wParam);
    } catch (const std::exception& e) {
        write_error(std::string("fatal: ") + e.what());
        MessageBoxW(nullptr, L"Yoizentra hit an error and has to close. Details are in %APPDATA%\\Yoizentra\\error.log.",
                    L"Yoizentra", MB_ICONERROR);
        code = 1;
    }
    CoUninitialize();
    ExitProcess(static_cast<UINT>(code));
}
