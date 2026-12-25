#pragma once

#include <windows.h>
#include <wrl/client.h>

#include <cstdint>
#include <string>

using Microsoft::WRL::ComPtr;

// Writes one line to %LOCALAPPDATA%\Parde\parde.log. The file is restarted when
// it grows past a small limit, so it never needs cleaning up.
void Log(const wchar_t* format, ...);

// Logs a failed HRESULT with a short description and returns whether it failed.
bool Failed(HRESULT hr, const wchar_t* what);

// %LOCALAPPDATA%\Parde, created on first use.
const std::wstring& DataFolder();

// Media Foundation counts time in units of 100 nanoseconds.
constexpr int64_t kTicksPerSecond = 10'000'000;
