#include "settings.h"

namespace {

constexpr wchar_t kSection[] = L"Parde";
constexpr wchar_t kRunKey[] = L"Software\\Microsoft\\Windows\\CurrentVersion\\Run";
constexpr wchar_t kRunName[] = L"Parde";

const std::wstring& File() {
    static const std::wstring path = DataFolder() + L"\\settings.ini";
    return path;
}

// Windows writes these files in the system's old code page unless they already
// start with this mark, and that would break file names in most languages.
void MakeUnicode() {
    HANDLE file = CreateFileW(File().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    const WORD mark = 0xFEFF;
    DWORD written = 0;
    WriteFile(file, &mark, sizeof(mark), &written, nullptr);
    CloseHandle(file);
}

void Write(const wchar_t* key, const std::wstring& value) {
    WritePrivateProfileStringW(kSection, key, value.c_str(), File().c_str());
}

std::wstring Read(const wchar_t* key) {
    std::wstring value(32768, L'\0');
    value.resize(GetPrivateProfileStringW(kSection, key, L"", value.data(), static_cast<DWORD>(value.size()),
                                          File().c_str()));
    return value;
}

std::wstring RunCommand() {
    wchar_t path[MAX_PATH * 4];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return L"\"" + std::wstring(path, length) + L"\"";
}

}  // namespace

void Settings::Load() {
    video = Read(L"video");
    copy = Read(L"copy");
    fps = GetPrivateProfileIntW(kSection, L"fps", 20, File().c_str());
    if (fps != 24 && fps != 30 && fps != 60) fps = 20;
    const UINT stored = GetPrivateProfileIntW(kSection, L"layout", 0, File().c_str());
    layout = stored <= 3 ? static_cast<importer::Layout>(stored) : importer::Layout::Fill;
    decodeOnGpu = GetPrivateProfileIntW(kSection, L"decode_on_gpu", 1, File().c_str()) != 0;
    pauseWhenCovered = GetPrivateProfileIntW(kSection, L"pause_when_covered", 1, File().c_str()) != 0;
    paused = GetPrivateProfileIntW(kSection, L"paused", 0, File().c_str()) != 0;
}

void Settings::Save() const {
    MakeUnicode();
    Write(L"video", video);
    Write(L"copy", copy);
    Write(L"fps", std::to_wstring(fps));
    Write(L"layout", std::to_wstring(static_cast<UINT>(layout)));
    Write(L"decode_on_gpu", decodeOnGpu ? L"1" : L"0");
    Write(L"pause_when_covered", pauseWhenCovered ? L"1" : L"0");
    Write(L"paused", paused ? L"1" : L"0");
}

bool StartsWithWindows() {
    wchar_t command[MAX_PATH * 4 + 2];
    DWORD bytes = sizeof(command);
    if (RegGetValueW(HKEY_CURRENT_USER, kRunKey, kRunName, RRF_RT_REG_SZ, nullptr, command, &bytes) != ERROR_SUCCESS) {
        return false;
    }
    return _wcsicmp(command, RunCommand().c_str()) == 0;
}

void SetStartsWithWindows(bool on) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRunKey, 0, KEY_SET_VALUE, &key) != ERROR_SUCCESS) return;
    if (on) {
        const std::wstring command = RunCommand();
        RegSetValueExW(key, kRunName, 0, REG_SZ, reinterpret_cast<const BYTE*>(command.c_str()),
                       static_cast<DWORD>((command.size() + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, kRunName);
    }
    RegCloseKey(key);
}
