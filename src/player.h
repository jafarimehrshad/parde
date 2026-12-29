#pragma once

#include "common.h"

#include <atomic>
#include <thread>

// Plays one clip into one window, for ever, on a thread of its own.
class Player {
public:
    Player();
    ~Player();

    // `screen` is the Screen::id of the one the window is on.
    void Start(HWND window, const std::wstring& screen, const std::wstring& clip, bool decodeOnGpu);
    void Stop();

    // A paused player leaves its last picture on the screen and sleeps.
    void SetPaused(bool paused);

    bool Running() const { return thread_.joinable(); }

private:
    enum class Outcome { Stopped, Failed };

    void Run(HWND window, std::wstring screen, std::wstring clip, bool decodeOnGpu);
    Outcome Play(HWND window, const std::wstring& screen, const std::wstring& clip, bool decodeOnGpu);
    bool SleepUntil(int64_t qpc);  // false when woken early by a command

    std::thread thread_;
    HANDLE wake_ = nullptr;
    HANDLE timer_ = nullptr;
    std::atomic<bool> quit_{false};
    std::atomic<bool> paused_{false};
    int64_t qpcPerSecond_ = 1;
};
