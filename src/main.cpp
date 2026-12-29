#include "app.h"

#include <mfapi.h>
#include <shellapi.h>

// parde.exe                 starts, or asks for a video when it already runs
// parde.exe "video.mp4"     plays that video
// parde.exe --quit          stops the running one
//
// With --screen 2, the first two are about the second screen in the menu instead
// of the main one.

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    std::wstring video;
    UINT screen = 1;
    bool quit = false;
    int count = 0;
    if (PWSTR* args = CommandLineToArgvW(GetCommandLineW(), &count)) {
        for (int i = 1; i < count; ++i) {
            if (wcscmp(args[i], L"--quit") == 0) {
                quit = true;
            } else if (wcscmp(args[i], L"--screen") == 0 && i + 1 < count) {
                screen = static_cast<UINT>(_wtoi(args[++i]));
            } else {
                std::wstring full(32768, L'\0');
                full.resize(GetFullPathNameW(args[i], static_cast<DWORD>(full.size()), full.data(), nullptr));
                video = full;
            }
        }
        LocalFree(args);
    }

    // Only one at a time. The name lasts as long as the process does.
    CreateMutexW(nullptr, FALSE, L"Local\\Parde.Wallpaper");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        App::Forward(video, screen, quit);
        return 0;
    }
    if (quit) return 0;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (Failed(MFStartup(MF_VERSION, MFSTARTUP_LITE), L"Starting Media Foundation")) return 1;
    int code = 1;
    {
        App app(instance);
        if (app.Start(video, screen)) code = app.Run();
    }
    MFShutdown();
    CoUninitialize();
    return code;
}
