#include "app.h"

#include "desktop.h"
#include "dialogs.h"
#include "visibility.h"

#include <windowsx.h>
#include <wtsapi32.h>

#include <algorithm>

namespace {

constexpr wchar_t kAppClass[] = L"PardeApp";
constexpr wchar_t kWallpaperClass[] = L"PardeWallpaper";

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kConvertedMessage = WM_APP + 2;
constexpr UINT kChooseMessage = WM_APP + 3;  // wParam: the number of the screen
constexpr UINT kUseMessage = WM_APP + 4;     // there is something in asked_

constexpr UINT_PTR kWatchTimer = 1;    // once a second
constexpr UINT_PTR kSoonTimer = 2;     // right after a window changed
constexpr UINT_PTR kScreensTimer = 3;  // right after the screens changed
constexpr UINT_PTR kSettledTimer = 4;  // once a new resolution has settled
constexpr UINT kSettledDelay = 8000;

enum Command : UINT {
    kPause = 100,
    kPauseWhenCovered,
    kDecodeOnCpu,
    kStartWithWindows,
    kQuit,
};

// From here on, each screen has kPerScreen commands.
constexpr UINT kScreens = 1000;

enum ScreenCommand : UINT {
    kChoose,
    kRemove,
    kFps20,
    kFps24,
    kFps30,
    kFps60,
    kFill,  // in the order of importer::Layout
    kFit,
    kStretch,
    kCrop,
    kPerScreen,
};

// Missing from the MinGW headers.
constexpr GUID kPowerSaving = {0xe00958c0, 0xc213, 0x4ace, {0xac, 0x77, 0xfe, 0xcc, 0xed, 0x2e, 0xee, 0xa5}};
constexpr GUID kEnergySaver = {0x550e8400, 0xe29b, 0x41d4, {0xa7, 0x16, 0x44, 0x66, 0x55, 0x44, 0x00, 0x00}};

App* theApp = nullptr;

bool Exists(const std::wstring& path) {
    return !path.empty() && GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::wstring CopyFor(const Screen& screen, const Wallpaper& wallpaper) {
    return importer::CopyPath(wallpaper.video, screen.Width(), screen.Height(), wallpaper.fps, wallpaper.layout);
}

UINT Check(bool on) { return on ? MF_CHECKED : MF_UNCHECKED; }

// Adds the submenus with a screen's frame rate and layout.
void AddQuality(HMENU menu, UINT firstCommand, const Wallpaper& wallpaper, UINT state) {
    const HMENU rates = CreatePopupMenu();
    const auto addRate = [&](UINT fps, UINT command, const wchar_t* text) {
        AppendMenuW(rates, MF_STRING | Check(wallpaper.fps == fps), firstCommand + command, text);
    };
    addRate(20, kFps20, L"20 frames per second (lightest)");
    addRate(24, kFps24, L"24 frames per second (like a film)");
    addRate(30, kFps30, L"30 frames per second");
    addRate(60, kFps60, L"60 frames per second (heaviest)");

    constexpr const wchar_t* kLayouts[] = {L"Fill the screen (cuts off what doesn't fit)", L"Fit the whole video (black bars)",
                                           L"Stretch to the screen (changes its shape)",
                                           L"Crop to the middle (original size)"};
    const HMENU layouts = CreatePopupMenu();
    for (UINT i = 0; i < ARRAYSIZE(kLayouts); ++i) {
        AppendMenuW(layouts, MF_STRING | Check(static_cast<UINT>(wallpaper.layout) == i), firstCommand + kFill + i,
                    kLayouts[i]);
    }

    AppendMenuW(menu, MF_POPUP | state, reinterpret_cast<UINT_PTR>(rates), L"Smoothness");
    AppendMenuW(menu, MF_POPUP | state, reinterpret_cast<UINT_PTR>(layouts), L"Layout");
}

// Menus underline the letter after an ampersand, unless there are two.
std::wstring ForMenu(std::wstring text) {
    for (size_t at = 0; (at = text.find(L'&', at)) != std::wstring::npos; at += 2) text.insert(at, 1, L'&');
    return text;
}

}  // namespace

// Starting and stopping

bool App::Forward(const std::wstring& video, UINT screen, bool quit) {
    HWND running = FindWindowW(kAppClass, nullptr);
    if (!running) return false;
    DWORD process = 0;
    GetWindowThreadProcessId(running, &process);
    AllowSetForegroundWindow(process);
    if (quit) {
        PostMessageW(running, WM_CLOSE, 0, 0);
    } else if (video.empty()) {
        PostMessageW(running, kChooseMessage, screen, 0);
    } else {
        COPYDATASTRUCT data{screen, static_cast<DWORD>(video.size() * sizeof(wchar_t)),
                            const_cast<wchar_t*>(video.data())};
        SendMessageW(running, WM_COPYDATA, 0, reinterpret_cast<LPARAM>(&data));
    }
    return true;
}

bool App::Start(const std::wstring& video, UINT screen) {
    theApp = this;

    WNDCLASSW appClass{};
    appClass.lpfnWndProc = WindowProc;
    appClass.hInstance = instance_;
    appClass.lpszClassName = kAppClass;
    RegisterClassW(&appClass);
    WNDCLASSW wallpaperClass{};
    wallpaperClass.lpfnWndProc = WallpaperProc;
    wallpaperClass.hInstance = instance_;
    wallpaperClass.lpszClassName = kWallpaperClass;
    RegisterClassW(&wallpaperClass);

    // Explorer announces a new taskbar only to top-level windows, so this can't
    // be a message-only one. It is never shown.
    taskbarCreated_ = RegisterWindowMessageW(L"TaskbarCreated");
    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kAppClass, L"Parde", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, instance_,
                              nullptr);
    if (!window_) return false;

    settings_.Load();
    ShowTrayIcon();
    WTSRegisterSessionNotification(window_, NOTIFY_FOR_THIS_SESSION);
    const GUID* const notes[] = {&GUID_CONSOLE_DISPLAY_STATE, &kPowerSaving, &kEnergySaver};
    for (int i = 0; i < 3; ++i) {
        powerNotes_[i] = RegisterPowerSettingNotification(window_, notes[i], DEVICE_NOTIFY_WINDOW_HANDLE);
    }
    hooks_[0] = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnWindowEvent, 0, 0,
                                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    hooks_[1] = SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MINIMIZEEND, nullptr, OnWindowEvent, 0, 0,
                                WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SetCoalescableTimer(window_, kWatchTimer, 1000, nullptr, 250);

    FindScreens();
    Refresh(video.empty());
    if (!video.empty()) {
        UseVideo(screen, video);
        Refresh(true);
    } else if (screen > 1 || (settings_.main.video.empty() && settings_.own.empty())) {
        asked_.emplace_back(screen, L"");
        PostMessageW(window_, kUseMessage, 0, 0);
    }
    return true;
}

int App::Run() {
    MSG message;
    while (GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return static_cast<int>(message.wParam);
}

App::~App() {
    progress_.cancel = true;
    if (converter_.joinable()) converter_.join();
    walls_.clear();
    theApp = nullptr;
}

// Choosing and converting

void App::ChooseVideo(const Screen& screen) {
    if (busy_ || !converted_) return;
    Wallpaper wanted = ChoiceFor(screen);
    busy_ = true;
    const std::wstring video =
        dialogs::ChooseVideo(L"Choose a video for " + (walls_.size() > 1 ? NameOf(screen) : L"your desktop"),
                             wanted.video.empty() ? settings_.main.video : wanted.video);
    busy_ = false;
    if (video.empty()) return;
    wanted.video = video;
    Change(screen, std::move(wanted));
}

// Plays a video on the screen with this number, or lets the user pick one.
void App::UseVideo(UINT number, const std::wstring& video) {
    if (busy_ || !converted_) return;
    if (number < 1 || number > walls_.size()) {
        dialogs::ShowError(L"There is no screen " + std::to_wstring(number),
                           L"The menu of the curtain icon, near the clock, shows the number of each screen.");
        return;
    }
    const Screen screen = walls_[number - 1]->screen;
    if (video.empty()) {
        ChooseVideo(screen);
        return;
    }
    Wallpaper wanted = ChoiceFor(screen);
    wanted.video = video;
    Change(screen, std::move(wanted));
}

// Does the next thing in asked_, unless something else is going on. Then Watch's
// timer comes back to it.
void App::UseAsked() {
    if (busy_ || !converted_ || asked_.empty()) return;
    const auto [number, video] = std::move(asked_.front());
    asked_.erase(asked_.begin());
    UseVideo(number, video);
}

// Gives a screen what the user asked for: another video, another frame rate or
// layout for the same one, or nothing. What it had stays until that is ready.
void App::Change(const Screen& screen, Wallpaper wanted) {
    if (busy_ || !converted_) return;
    wanted.copy.clear();
    if (!wanted.video.empty()) {
        wanted.copy = CopyFor(screen, wanted);
        if (!Exists(wanted.copy)) {
            Convert(screen, wanted, false);
            return;
        }
    }
    settings_.Choose(screen.id, wanted, Connected());
    settings_.Save();
    Refresh(true);
}

// Makes the copy that a screen needs. OnConverted follows when that has ended.
void App::Convert(const Screen& screen, const Wallpaper& wallpaper, bool quiet) {
    if (converter_.joinable()) converter_.join();
    // Once is enough, even if the video changes meanwhile: it can be a file that is
    // still growing.
    for (const auto& wall : walls_) wall->tried |= wall->screen.id == screen.id;
    pendingScreen_ = screen;
    pending_ = wallpaper;
    quietly_ = quiet;
    progress_.percent = 0;
    progress_.cancel = false;
    converted_ = false;
    request_ = {wallpaper.video, CopyFor(screen, wallpaper), screen.id, screen.Width(), screen.Height(),
                wallpaper.fps,   wallpaper.layout};
    converter_ = std::thread([this] {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        reason_.clear();
        result_ = importer::Convert(request_, progress_, &reason_);
        CoUninitialize();
        converted_ = true;
        // With a progress dialog open, the result waits until that has closed.
        if (quietly_) PostMessageW(window_, kConvertedMessage, 0, 0);
    });
    UpdateTrayTip();
    if (!quiet) {
        busy_ = true;
        dialogs::ShowProgress(request_.source, progress_, converted_);
        busy_ = false;
        OnConverted();
    }
}

void App::OnConverted() {
    if (converter_.joinable()) converter_.join();
    UpdateTrayTip();
    if (!window_) return;  // the user quit meanwhile
    const bool done = result_ == importer::Result::Done;
    if (done && !quietly_) {
        pending_.copy = request_.target;
        settings_.Choose(pendingScreen_.id, pending_, Connected());
        settings_.Save();
    } else if (done) {
        const Wallpaper* chosen = settings_.Find(pendingScreen_);
        if (chosen && chosen->video == pending_.video) settings_.UseCopy(pendingScreen_, request_.target);
    } else if (result_ == importer::Result::Failed && !quietly_) {
        dialogs::ShowError(L"This video can't be used", reason_);
    }
    Refresh(true);  // plays the new copy, and starts on the next one if a screen needs it
    if (done) {
        std::vector<std::wstring> inUse = settings_.Copies();
        inUse.push_back(request_.target);
        importer::DeleteOtherCopies(inUse);
    }
}

// Playing

void App::Wall::Clear() {
    player.Stop();
    if (window && IsWindow(window)) DestroyWindow(window);
    window = nullptr;
    playing.clear();
    covered = false;
}

// Brings the list of walls up to date with the connected screens. A screen that
// is still there keeps playing. Refresh has to follow.
void App::FindScreens() {
    const auto mainGpu = [](const std::vector<std::unique_ptr<Wall>>& list) {
        const LUID gpu = list.empty() ? LUID{} : list.front()->screen.adapter;
        return int64_t(gpu.HighPart) << 32 | gpu.LowPart;
    };
    const int64_t gpuBefore = mainGpu(walls_);
    std::vector<std::unique_ptr<Wall>> walls;
    for (Screen& screen : screens::List()) {
        const auto known = std::find_if(walls_.begin(), walls_.end(),
                                        [&](const auto& wall) { return wall && wall->screen.id == screen.id; });
        walls.push_back(known != walls_.end() ? std::move(*known) : std::make_unique<Wall>());
        Screen& before = walls.back()->screen;
        if (!EqualRect(&before.area, &screen.area) || before.main != screen.main) {
            Log(L"Screen %zu%s: %ux%u at %ld,%ld", walls.size(), screen.main ? L" (main)" : L"", screen.Width(),
                screen.Height(), screen.area.left, screen.area.top);
        }
        before = std::move(screen);
    }
    walls_.swap(walls);
    walls.clear();  // what is left had its screen unplugged
    settings_.Recognise(Connected());
    // How pictures are shown depends on which GPU has the main screen.
    const bool startAgain = mainGpu(walls_) != gpuBefore;
    for (const auto& wall : walls_) {
        if (startAgain) wall->player.Stop();
        if (wall->window && IsWindow(wall->window)) desktop::Reposition(wall->window, wall->screen.area);
    }
}

// Makes every screen play what was chosen for it. Without `convert`, screens that
// need a new copy keep the old one for now.
void App::Refresh(bool convert) {
    if (!window_) return;  // the user quit while a dialog was open
    for (const auto& wall : walls_) Show(*wall, convert);
    UpdatePause();
    UpdateTrayTip();
}

void App::Show(Wall& wall, bool convert) {
    Wallpaper* chosen = settings_.Find(wall.screen);
    if (!chosen || chosen->video.empty()) {
        wall.Clear();
        return;
    }
    const std::wstring wanted = CopyFor(wall.screen, *chosen);
    const bool ready = Exists(wanted);
    if (ready) settings_.UseCopy(wall.screen, wanted);
    // Until there is a copy for this size, the last one is scaled.
    if ((chosen->copy != wall.playing || !wall.player.Running()) && Exists(chosen->copy)) Play(wall, chosen->copy);
    if (ready || !convert || busy_ || !converted_ || wall.tried) return;
    if (!Exists(chosen->video)) {
        Log(L"The original video is gone; %s",
            wall.player.Running() ? L"playing the copy made earlier" : L"there is no copy");
        return;
    }
    Convert(wall.screen, *chosen, true);
}

void App::Play(Wall& wall, const std::wstring& copy) {
    wall.player.Stop();
    wall.playing = copy;
    if (!wall.window || !IsWindow(wall.window) || !desktop::Reposition(wall.window, wall.screen.area)) {
        if (wall.window && IsWindow(wall.window)) DestroyWindow(wall.window);
        wall.window = desktop::CreateWallpaperWindow(instance_, kWallpaperClass, wall.screen.area);
        if (!wall.window) return;  // Watch tries again once there is a desktop
        ShowWindow(wall.window, SW_SHOWNOACTIVATE);
    }
    wall.covered = visibility::IsCovered(wall.screen.area, visibility::OpaqueWindows());
    UpdatePause();
    wall.player.Start(wall.window, wall.screen.id, copy, settings_.decodeOnGpu);
}

void App::Watch() {
    const std::vector<RECT> windows = visibility::OpaqueWindows();
    for (const auto& wall : walls_) {
        if (wall->playing.empty()) continue;
        if (!desktop::InPlace(wall->window, wall->screen.area)) {
            if (wall->window && IsWindow(wall->window) && desktop::Reposition(wall->window, wall->screen.area)) {
                Log(L"Explorer changed the desktop; moved back into place");
            } else if (Exists(wall->playing)) {
                Log(L"The desktop was rebuilt; starting again on the new one");
                Play(*wall, std::wstring(wall->playing));
            }
        }
        wall->covered = visibility::IsCovered(wall->screen.area, windows);
    }
    UpdatePause();
}

// Some reasons to pause are about the whole PC. Windows can also cover one screen
// and leave the others in view.
void App::UpdatePause() {
    const wchar_t* reason = settings_.paused                 ? L"paused"
                            : asleep_                        ? L"paused while the PC sleeps"
                            : screenOff_                     ? L"paused while the screen is off"
                            : locked_                        ? L"paused while the PC is locked"
                            : batterySaver_ || energySaver_  ? L"paused to save battery"
                                                             : nullptr;
    bool any = false, inView = false;
    for (const auto& wall : walls_) {
        const bool hidden = wall->covered && settings_.pauseWhenCovered;
        wall->player.SetPaused(reason || hidden);
        if (wall->playing.empty()) continue;
        any = true;
        if (!hidden) inView = true;
    }
    if (!reason && any && !inView) reason = L"paused behind your windows";
    if (reason == pauseReason_) return;
    pauseReason_ = reason;
    Log(L"Now %s", reason ? reason : L"playing");
    UpdateTrayTip();
}

// Tray

void App::ShowTrayIcon() {
    tray_ = {};
    tray_.cbSize = sizeof(tray_);
    tray_.hWnd = window_;
    tray_.uID = 1;
    tray_.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    tray_.uCallbackMessage = kTrayMessage;
    tray_.hIcon = static_cast<HICON>(LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON,
                                                GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
                                                LR_SHARED));
    wcscpy_s(tray_.szTip, L"Parde");
    Shell_NotifyIconW(NIM_ADD, &tray_);
    tray_.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &tray_);
    UpdateTrayTip();
}

void App::UpdateTrayTip() {
    if (!window_) return;
    const bool playing =
        std::any_of(walls_.begin(), walls_.end(), [](const auto& wall) { return wall->player.Running(); });
    const wchar_t* state = !converted_    ? L"preparing your wallpaper"
                           : pauseReason_ ? pauseReason_
                           : playing      ? L"playing"
                                          : L"no video chosen";
    _snwprintf_s(tray_.szTip, _TRUNCATE, L"Parde: %s", state);
    tray_.uFlags = NIF_TIP | NIF_SHOWTIP;
    Shell_NotifyIconW(NIM_MODIFY, &tray_);
}

std::vector<Screen> App::Connected() const {
    std::vector<Screen> list;
    for (const auto& wall : walls_) list.push_back(wall->screen);
    return list;
}

// As in "Screen 2: DELL U2720Q". The number tells equal ones apart.
std::wstring App::NameOf(const Screen& screen) const {
    std::wstring name = L"Screen";
    for (size_t i = 0; i < walls_.size(); ++i) {
        if (walls_[i]->screen.id == screen.id) name += L" " + std::to_wstring(i + 1);
    }
    if (!screen.name.empty()) name += L": " + screen.name;
    return name;
}

// What a screen has now, to start a change from. One without a choice of its own
// gets the frame rate and layout of the main screen.
Wallpaper App::ChoiceFor(const Screen& screen) {
    if (const Wallpaper* chosen = settings_.Find(screen)) return *chosen;
    Wallpaper none = settings_.main;
    none.video.clear();
    none.copy.clear();
    return none;
}

void App::ShowMenu(POINT at) {
    const HMENU menu = CreatePopupMenu();
    const UINT ready = converted_ && !busy_ ? MF_ENABLED : MF_GRAYED;
    const std::vector<Screen> shown = Connected();  // they can change while the menu is open

    // With one screen, its commands are in the menu itself.
    const bool single = shown.size() == 1;
    if (single) {
        AppendMenuW(menu, MF_STRING | ready, kScreens + kChoose, L"Choose a video…");
        SetMenuDefaultItem(menu, kScreens + kChoose, FALSE);
    } else {
        for (UINT i = 0; i < shown.size(); ++i) {
            const UINT first = kScreens + i * kPerScreen;
            const Wallpaper wallpaper = ChoiceFor(shown[i]);
            const UINT changeable = wallpaper.video.empty() ? MF_GRAYED : ready;
            const HMENU own = CreatePopupMenu();
            AppendMenuW(own, MF_STRING | ready, first + kChoose, L"Choose a video…");
            AddQuality(own, first, wallpaper, changeable);
            AppendMenuW(own, MF_SEPARATOR, 0, nullptr);
            AppendMenuW(own, MF_STRING | changeable, first + kRemove, L"Remove the video");
            SetMenuDefaultItem(own, first + kChoose, FALSE);
            const std::wstring name = ForMenu(NameOf(shown[i])) + (shown[i].main ? L" (main)" : L"");
            AppendMenuW(menu, MF_POPUP, reinterpret_cast<UINT_PTR>(own), name.c_str());
        }
        if (!shown.empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    }
    AppendMenuW(menu, MF_STRING, kPause, settings_.paused ? L"Resume" : L"Pause");
    if (single) {
        AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
        AddQuality(menu, kScreens, ChoiceFor(shown[0]), ready);
    }
    AppendMenuW(menu, MF_STRING | Check(settings_.pauseWhenCovered), kPauseWhenCovered,
                L"Pause when windows cover the desktop");
    AppendMenuW(menu, MF_STRING | Check(!settings_.decodeOnGpu), kDecodeOnCpu, L"Decode on the CPU (uses more power)");
    AppendMenuW(menu, MF_STRING | Check(StartsWithWindows()), kStartWithWindows, L"Start with Windows");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kQuit, L"Quit");

    // Without the focus, the menu would not close when the user clicks elsewhere.
    SetForegroundWindow(window_);
    const UINT command = static_cast<UINT>(TrackPopupMenuEx(
        menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, at.x, at.y, window_, nullptr));
    PostMessageW(window_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    if (command >= kScreens) {
        OnScreenCommand(shown[(command - kScreens) / kPerScreen], (command - kScreens) % kPerScreen);
    } else if (command) {
        OnCommand(command);
    }
}

void App::OnScreenCommand(const Screen& screen, UINT command) {
    if (command == kChoose) {
        ChooseVideo(screen);
        return;
    }
    Wallpaper wanted = ChoiceFor(screen);
    if (command == kRemove) {
        wanted.video.clear();
    } else if (command >= kFill) {
        wanted.layout = static_cast<importer::Layout>(command - kFill);
    } else {
        wanted.fps = command == kFps20 ? 20 : command == kFps24 ? 24 : command == kFps30 ? 30 : 60;
    }
    if (!wanted.video.empty() && !Exists(wanted.video)) {
        dialogs::ShowError(L"This can't be changed now", L"The original video file is no longer there.");
        return;
    }
    Change(screen, std::move(wanted));
}

void App::OnCommand(UINT command) {
    switch (command) {
        case kPause:
            settings_.paused = !settings_.paused;
            settings_.Save();
            UpdatePause();
            break;
        case kPauseWhenCovered:
            settings_.pauseWhenCovered = !settings_.pauseWhenCovered;
            settings_.Save();
            Watch();
            break;
        case kDecodeOnCpu:
            settings_.decodeOnGpu = !settings_.decodeOnGpu;
            settings_.Save();
            for (const auto& wall : walls_) {
                if (Exists(wall->playing)) Play(*wall, std::wstring(wall->playing));
            }
            break;
        case kStartWithWindows:
            SetStartsWithWindows(!StartsWithWindows());
            break;
        case kQuit:
            DestroyWindow(window_);
            break;
    }
}

// Messages

void CALLBACK App::OnWindowEvent(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD) {
    // Windows animate for a moment, so look shortly afterwards, and once for a
    // whole burst of events.
    if (theApp) SetTimer(theApp->window_, kSoonTimer, 300, nullptr);
}

LRESULT CALLBACK App::WallpaperProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == WM_ERASEBKGND) return 1;
    return DefWindowProcW(window, message, wParam, lParam);
}

LRESULT CALLBACK App::WindowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (theApp && theApp->window_ == window) return theApp->Handle(message, wParam, lParam);
    return DefWindowProcW(window, message, wParam, lParam);
}

void App::OnPowerSetting(const POWERBROADCAST_SETTING& setting) {
    const DWORD value = setting.DataLength >= sizeof(DWORD) ? *reinterpret_cast<const DWORD*>(setting.Data) : 0;
    if (setting.PowerSetting == GUID_CONSOLE_DISPLAY_STATE) screenOff_ = value == 0;
    if (setting.PowerSetting == kPowerSaving) batterySaver_ = value != 0;
    if (setting.PowerSetting == kEnergySaver) energySaver_ = value != 0;
    UpdatePause();
}

LRESULT App::Handle(UINT message, WPARAM wParam, LPARAM lParam) {
    if (message == taskbarCreated_) {
        ShowTrayIcon();
        SetTimer(window_, kSoonTimer, 1000, nullptr);
        return 0;
    }
    switch (message) {
        case kTrayMessage:
            if (LOWORD(lParam) == WM_CONTEXTMENU || LOWORD(lParam) == NIN_SELECT || LOWORD(lParam) == NIN_KEYSELECT) {
                ShowMenu({GET_X_LPARAM(wParam), GET_Y_LPARAM(wParam)});
            }
            return 0;
        case kChooseMessage:
            UseVideo(std::max<UINT>(static_cast<UINT>(wParam), 1), L"");
            return 0;
        case kUseMessage:
            UseAsked();
            return 0;
        case kConvertedMessage:
            if (converted_) OnConverted();
            return 0;
        case WM_COPYDATA: {
            const auto* data = reinterpret_cast<const COPYDATASTRUCT*>(lParam);
            if (data->cbData < sizeof(wchar_t)) return FALSE;
            // Answer the sender first: converting can take a while.
            asked_.emplace_back(static_cast<UINT>(data->dwData),
                                std::wstring(static_cast<const wchar_t*>(data->lpData), data->cbData / sizeof(wchar_t)));
            PostMessageW(window_, kUseMessage, 0, 0);
            return TRUE;
        }
        case WM_TIMER:
            if (wParam != kWatchTimer) KillTimer(window_, wParam);
            if (wParam == kScreensTimer) {
                FindScreens();
                Refresh(false);
            } else if (wParam == kSettledTimer) {
                if (busy_ || !converted_) {
                    SetTimer(window_, kSettledTimer, kSettledDelay, nullptr);
                    return 0;
                }
                FindScreens();  // Windows can't always name a screen that was just plugged in
                for (const auto& wall : walls_) wall->tried = false;
                Refresh(true);
            } else {
                Watch();
                if (wParam == kWatchTimer) UseAsked();
            }
            return 0;
        case WM_DISPLAYCHANGE:
            SetTimer(window_, kScreensTimer, 100, nullptr);
            // Games change the resolution for a while, so wait before making a
            // copy for the new one. Until then the old copy is scaled.
            SetTimer(window_, kSettledTimer, kSettledDelay, nullptr);
            return 0;
        case WM_WTSSESSION_CHANGE:
            if (wParam == WTS_SESSION_LOCK || wParam == WTS_CONSOLE_DISCONNECT) locked_ = true;
            if (wParam == WTS_SESSION_UNLOCK || wParam == WTS_CONSOLE_CONNECT) locked_ = false;
            UpdatePause();
            return 0;
        case WM_POWERBROADCAST:
            if (wParam == PBT_POWERSETTINGCHANGE) {
                OnPowerSetting(*reinterpret_cast<const POWERBROADCAST_SETTING*>(lParam));
            } else if (wParam == PBT_APMSUSPEND || wParam == PBT_APMRESUMEAUTOMATIC) {
                asleep_ = wParam == PBT_APMSUSPEND;
                UpdatePause();
            }
            return TRUE;
        case WM_CLOSE:
            DestroyWindow(window_);
            return 0;
        case WM_ENDSESSION:
            if (wParam) DestroyWindow(window_);
            return 0;
        case WM_DESTROY:
            progress_.cancel = true;
            for (HWINEVENTHOOK& hook : hooks_) {
                if (hook) UnhookWinEvent(hook);
                hook = nullptr;
            }
            for (HPOWERNOTIFY& note : powerNotes_) {
                if (note) UnregisterPowerSettingNotification(note);
                note = nullptr;
            }
            WTSUnRegisterSessionNotification(window_);
            Shell_NotifyIconW(NIM_DELETE, &tray_);
            for (const auto& wall : walls_) wall->Clear();
            window_ = nullptr;
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(window_, message, wParam, lParam);
}
