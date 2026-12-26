#pragma once

#include "common.h"
#include "importer.h"
#include "player.h"
#include "settings.h"

#include <shellapi.h>

#include <atomic>
#include <thread>

// The tray icon and everything that decides what plays and when.
class App {
public:
    explicit App(HINSTANCE instance) : instance_(instance) {}
    ~App();

    bool Start(const std::wstring& video);
    int Run();

    // Hands a command to a Parde that is already running.
    static bool Forward(const std::wstring& video, bool quit);

private:
    static LRESULT CALLBACK WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static LRESULT CALLBACK WallpaperProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam);
    static void CALLBACK OnWindowEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD);
    LRESULT Handle(UINT message, WPARAM wParam, LPARAM lParam);
    void OnPowerSetting(const POWERBROADCAST_SETTING& setting);

    // Playing
    void Reconvert();
    void RememberPlayingSettings();
    void KeepPlayingSettings();
    void Use(const std::wstring& video, bool quiet);
    void OnConverted();
    void Play(const std::wstring& copy);
    void PlaceWallpaper();
    void RemoveWallpaper();
    void Watch();
    void UpdatePause();

    // Tray
    void ShowTrayIcon();
    void UpdateTrayTip();
    void ShowMenu(POINT at);
    void OnCommand(UINT command);
    void ChooseVideo();

    HINSTANCE instance_;
    HWND window_ = nullptr;
    HWND wallpaper_ = nullptr;
    HWINEVENTHOOK hooks_[2] = {};
    HPOWERNOTIFY powerNotes_[3] = {};
    UINT taskbarCreated_ = 0;
    NOTIFYICONDATAW tray_{};

    Settings settings_;
    Player player_;
    std::wstring playing_;  // the copy it was last given

    std::thread converter_;
    importer::Request request_;
    importer::Progress progress_;
    std::atomic<bool> converted_{true};
    importer::Result result_ = importer::Result::Done;
    std::wstring reason_;
    std::wstring pendingVideo_;
    bool quietly_ = false;
    UINT playingFps_ = 20;
    importer::Layout playingLayout_ = importer::Layout::Fill;
    bool busy_ = false;  // a dialog is open

    // Reasons to stand still
    bool covered_ = false;
    bool locked_ = false;
    bool screenOff_ = false;
    bool asleep_ = false;
    bool batterySaver_ = false;
    bool energySaver_ = false;
    const wchar_t* pauseReason_ = nullptr;
};
