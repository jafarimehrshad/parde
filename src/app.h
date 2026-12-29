#pragma once

#include "common.h"
#include "importer.h"
#include "player.h"
#include "screens.h"
#include "settings.h"

#include <shellapi.h>

#include <atomic>
#include <memory>
#include <thread>
#include <utility>
#include <vector>

// The tray icon and everything that decides what plays where and when.
class App {
public:
    explicit App(HINSTANCE instance) : instance_(instance) {}
    ~App();

    // Screens are numbered from 1, as in the menu.
    bool Start(const std::wstring& video, UINT screen);
    int Run();

    // Hands a command to a Parde that is already running.
    static bool Forward(const std::wstring& video, UINT screen, bool quit);

private:
    // A connected screen and what plays on it.
    struct Wall {
        Screen screen;
        HWND window = nullptr;
        Player player;
        std::wstring playing;  // the copy it was last given
        bool tried = false;    // to make a copy, since the screens last changed
        bool covered = false;

        ~Wall() { Clear(); }
        void Clear();
    };

    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK WallpaperProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
    void OnPowerSetting(const POWERBROADCAST_SETTING& setting);

    // Choosing and converting
    void ChooseVideo(const Screen& screen);
    void UseVideo(UINT number, const std::wstring& video);
    void UseAsked();
    void Change(const Screen& screen, Wallpaper wanted);
    void Convert(const Screen& screen, const Wallpaper& wallpaper, bool quiet);
    void OnConverted();

    // Playing
    void FindScreens();
    void Refresh(bool convert);
    void Show(Wall& wall, bool convert);
    void Play(Wall& wall, const std::wstring& copy);
    void Watch();
    void UpdatePause();

    // Tray
    void ShowTrayIcon();
    void UpdateTrayTip();
    void ShowMenu(POINT at);
    void OnCommand(UINT command);
    void OnScreenCommand(const Screen& screen, UINT command);

    std::vector<Screen> Connected() const;
    std::wstring NameOf(const Screen& screen) const;
    Wallpaper ChoiceFor(const Screen& screen);

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HWINEVENTHOOK hooks_[2] = {};
    HPOWERNOTIFY powerNotes_[3] = {};
    UINT taskbarCreated_ = 0;
    NOTIFYICONDATAW tray_{};

    Settings settings_;
    // In the order of the menu. Only FindScreens changes the list, and it runs from
    // the message loop alone. Dialogs and menus have such a loop too, so nothing
    // may hold on to a Wall while one is open.
    std::vector<std::unique_ptr<Wall>> walls_;

    // One copy is made at a time.
    std::thread converter_;
    importer::Request request_;
    importer::Progress progress_;
    std::atomic<bool> converted_{true};
    importer::Result result_ = importer::Result::Done;
    std::wstring reason_;
    Screen pendingScreen_;
    Wallpaper pending_;
    bool quietly_ = false;
    bool busy_ = false;  // a dialog is open

    // What the command line asked for: a screen's number and a video, or none to
    // let the user pick one. It waits here while Parde is busy.
    std::vector<std::pair<UINT, std::wstring>> asked_;

    // Reasons to stand still
    bool locked_ = false;
    bool screenOff_ = false;
    bool asleep_ = false;
    bool batterySaver_ = false;
    bool energySaver_ = false;
    const wchar_t* pauseReason_ = nullptr;
};
