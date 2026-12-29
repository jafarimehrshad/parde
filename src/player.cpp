#include "player.h"

#include "clip.h"
#include "decoder.h"
#include "presenter.h"

namespace {

int64_t Now() {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return now.QuadPart;
}

}  // namespace

Player::Player() {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    qpcPerSecond_ = frequency.QuadPart;
    wake_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    timer_ = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
    if (!timer_) timer_ = CreateWaitableTimerExW(nullptr, nullptr, 0, TIMER_ALL_ACCESS);
}

Player::~Player() {
    Stop();
    CloseHandle(timer_);
    CloseHandle(wake_);
}

void Player::Start(HWND window, const std::wstring& screen, const std::wstring& clip, bool decodeOnGpu) {
    Stop();
    quit_ = false;
    thread_ = std::thread(&Player::Run, this, window, screen, clip, decodeOnGpu);
}

void Player::Stop() {
    if (!thread_.joinable()) return;
    quit_ = true;
    SetEvent(wake_);
    thread_.join();
}

void Player::SetPaused(bool paused) {
    if (paused_.exchange(paused) != paused) SetEvent(wake_);
}

bool Player::SleepUntil(int64_t qpc) {
    const int64_t left = qpc - Now();
    if (left <= 0) return true;
    LARGE_INTEGER due;
    due.QuadPart = -(left * kTicksPerSecond / qpcPerSecond_);
    if (due.QuadPart == 0) return true;
    SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE);
    const HANDLE handles[] = {wake_, timer_};
    return WaitForMultipleObjects(2, handles, FALSE, INFINITE) != WAIT_OBJECT_0;
}

void Player::Run(HWND window, std::wstring screen, std::wstring clip, bool decodeOnGpu) {
    SetThreadDescription(GetCurrentThread(), L"Parde player");
    CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    while (!quit_) {
        if (Play(window, screen, clip, decodeOnGpu) == Outcome::Stopped) break;
        // The graphics driver was reset, or the desktop is being rebuilt.
        if (!IsWindow(window)) break;
        WaitForSingleObject(wake_, 3000);
    }
    CoUninitialize();
}

Player::Outcome Player::Play(HWND window, const std::wstring& screen, const std::wstring& path,
                             bool decodeOnGpu) {
    Clip clip;
    Presenter presenter;
    Decoder decoder;  // goes first, as it uses the presenter's GPU
    if (!clip.Open(path)) return Outcome::Failed;
    if (!presenter.Open(window, screen)) return Outcome::Failed;
    if (!decoder.Open(clip, decodeOnGpu ? presenter.Device() : nullptr)) return Outcome::Failed;
    Log(L"Playing, decoding on the %s", decodeOnGpu ? L"GPU" : L"CPU");

    int64_t start = 0;  // clock time at which the picture with time zero is due
    bool started = false;

    while (!quit_) {
        ComPtr<IMFSample> picture;
        if (Failed(decoder.Next(clip, &picture), L"Decoding")) return Outcome::Failed;
        LONGLONG time = 0;
        picture->GetSampleTime(&time);
        const int64_t offset = time * qpcPerSecond_ / kTicksPerSecond;

        // Wait for the picture's turn. A command can end the wait early.
        while (!quit_) {
            if (paused_ && started) {
                presenter.Trim();
                while (paused_ && !quit_) WaitForSingleObject(wake_, INFINITE);
                started = false;
                continue;
            }
            // Also after a stall, carry on from here instead of racing to catch up.
            if (!started || Now() - (start + offset) > qpcPerSecond_ / 4) {
                start = Now() - offset;
                started = true;
            }
            if (SleepUntil(start + offset)) break;
        }
        if (quit_) break;

        ComPtr<IMFSample> retired;
        if (Failed(presenter.Show(std::move(picture), decoder.Format(), &retired), L"Showing a picture")) return Outcome::Failed;
        decoder.Recycle(std::move(retired));
    }
    return Outcome::Stopped;
}
