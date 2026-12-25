#include "common.h"

#include <shlobj.h>
#include <knownfolders.h>

#include <cstdarg>
#include <cstdio>
#include <mutex>

const std::wstring& DataFolder() {
    static const std::wstring folder = [] {
        std::wstring path;
        PWSTR base = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &base))) {
            path = base;
        }
        CoTaskMemFree(base);
        path += L"\\Parde";
        CreateDirectoryW(path.c_str(), nullptr);
        return path;
    }();
    return folder;
}

void Log(const wchar_t* format, ...) {
    static std::mutex mutex;

    wchar_t text[1024];
    va_list args;
    va_start(args, format);
    _vsnwprintf_s(text, _TRUNCATE, format, args);
    va_end(args);

    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t line[1100];
    _snwprintf_s(line, _TRUNCATE, L"%04d-%02d-%02d %02d:%02d:%02d.%03d  %s\r\n", now.wYear, now.wMonth,
                 now.wDay, now.wHour, now.wMinute, now.wSecond, now.wMilliseconds, text);

    char utf8[3400];
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof(utf8), nullptr, nullptr) - 1;
    if (bytes <= 0) return;

    std::lock_guard lock(mutex);
    const std::wstring path = DataFolder() + L"\\parde.log";
    HANDLE file = CreateFileW(path.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    LARGE_INTEGER size{};
    if (GetFileSizeEx(file, &size) && size.QuadPart > 256 * 1024) {
        CloseHandle(file);
        file = CreateFileW(path.c_str(), GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                           CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return;
    }
    DWORD written = 0;
    WriteFile(file, utf8, static_cast<DWORD>(bytes), &written, nullptr);
    CloseHandle(file);
}

bool Failed(HRESULT hr, const wchar_t* what) {
    if (SUCCEEDED(hr)) return false;
    Log(L"%s failed: 0x%08X", what, static_cast<unsigned>(hr));
    return true;
}
