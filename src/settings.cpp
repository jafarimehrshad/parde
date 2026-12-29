#include "settings.h"

namespace {

// The main screen's choice and everything that is not about one screen. Screens
// with their own choice have a section each, named by Screen::id.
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

void Write(const wchar_t* section, const wchar_t* key, const std::wstring& value) {
    WritePrivateProfileStringW(section, key, value.c_str(), File().c_str());
}

std::wstring Read(const wchar_t* section, const wchar_t* key) {
    std::wstring value(32768, L'\0');
    value.resize(GetPrivateProfileStringW(section, key, L"", value.data(), static_cast<DWORD>(value.size()),
                                          File().c_str()));
    return value;
}

UINT ReadNumber(const wchar_t* section, const wchar_t* key, UINT missing) {
    return GetPrivateProfileIntW(section, key, static_cast<INT>(missing), File().c_str());
}

Wallpaper ReadWallpaper(const wchar_t* section) {
    Wallpaper wallpaper;
    wallpaper.video = Read(section, L"video");
    wallpaper.copy = Read(section, L"copy");
    const UINT fps = ReadNumber(section, L"fps", 20);
    if (fps == 24 || fps == 30 || fps == 60) wallpaper.fps = fps;
    const UINT layout = ReadNumber(section, L"layout", 0);
    if (layout <= 3) wallpaper.layout = static_cast<importer::Layout>(layout);
    return wallpaper;
}

void WriteWallpaper(const wchar_t* section, const Wallpaper& wallpaper) {
    Write(section, L"video", wallpaper.video);
    Write(section, L"copy", wallpaper.copy);
    Write(section, L"fps", std::to_wstring(wallpaper.fps));
    Write(section, L"layout", std::to_wstring(static_cast<UINT>(wallpaper.layout)));
}

std::vector<std::wstring> Sections() {
    std::wstring names(32768, L'\0');
    names.resize(GetPrivateProfileSectionNamesW(names.data(), static_cast<DWORD>(names.size()), File().c_str()));
    // Each name ends with a zero.
    std::vector<std::wstring> sections;
    for (size_t start = 0; start < names.size();) {
        sections.emplace_back(names.c_str() + start);
        start += sections.back().size() + 1;
    }
    return sections;
}

std::wstring RunCommand() {
    wchar_t path[MAX_PATH * 4];
    const DWORD length = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
    return L"\"" + std::wstring(path, length) + L"\"";
}

// The part of a Screen::id that names the model, as in "\\\\?\\DISPLAY#GSM5CD6#". It
// is empty when Windows did not say which monitor it is.
std::wstring ModelOf(const std::wstring& id) {
    const size_t start = id.find(L'#');
    const size_t end = start == std::wstring::npos ? start : id.find(L'#', start + 1);
    return end == std::wstring::npos ? std::wstring() : id.substr(0, end + 1);
}

}  // namespace

void Settings::Load() {
    main = ReadWallpaper(kSection);
    own.clear();
    for (const std::wstring& section : Sections()) {
        if (section != kSection) own[section] = ReadWallpaper(section.c_str());
    }
    decodeOnGpu = ReadNumber(kSection, L"decode_on_gpu", 1) != 0;
    pauseWhenCovered = ReadNumber(kSection, L"pause_when_covered", 1) != 0;
    paused = ReadNumber(kSection, L"paused", 0) != 0;
}

void Settings::Save() const {
    MakeUnicode();
    WriteWallpaper(kSection, main);
    for (const auto& [screen, wallpaper] : own) WriteWallpaper(screen.c_str(), wallpaper);
    Write(kSection, L"decode_on_gpu", decodeOnGpu ? L"1" : L"0");
    Write(kSection, L"pause_when_covered", pauseWhenCovered ? L"1" : L"0");
    Write(kSection, L"paused", paused ? L"1" : L"0");
}

Wallpaper* Settings::Find(const Screen& screen) {
    const auto found = own.find(screen.id);
    if (found != own.end()) return &found->second;
    return screen.main ? &main : nullptr;
}

void Settings::Choose(const std::wstring& id, const Wallpaper& wallpaper, const std::vector<Screen>& connected) {
    bool isMain = false;
    for (const Screen& screen : connected) isMain |= screen.main && screen.id == id;
    if (!isMain || !own.empty()) {
        // From now on the screens differ, so the main one must keep what it shows, or
        // that it shows nothing, even if another one becomes the main screen.
        for (const Screen& screen : connected) {
            if (screen.main) own.try_emplace(screen.id, main);
        }
        own[id] = wallpaper;
    }
    if (isMain) main = wallpaper;
}

void Settings::UseCopy(const Screen& screen, const std::wstring& copy) {
    Wallpaper* chosen = Find(screen);
    if (!chosen || chosen->copy == copy) return;
    chosen->copy = copy;
    // The main entry is often about the same video, and would keep the old copy.
    if (main.video == chosen->video) main.copy = copy;
    Save();
}

void Settings::Recognise(const std::vector<Screen>& connected) {
    const auto isConnected = [&](const std::wstring& id) {
        for (const Screen& screen : connected) {
            if (screen.id == id) return true;
        }
        return false;
    };
    for (const Screen& screen : connected) {
        const std::wstring model = ModelOf(screen.id);
        if (model.empty() || own.count(screen.id)) continue;
        for (const auto& [id, wallpaper] : own) {
            if (ModelOf(id) != model || isConnected(id)) continue;
            Log(L"Recognised a monitor that was plugged in somewhere else before");
            WritePrivateProfileStringW(id.c_str(), nullptr, nullptr, File().c_str());
            own[screen.id] = Wallpaper(wallpaper);
            own.erase(std::wstring(id));
            Save();
            break;
        }
    }
}

std::vector<std::wstring> Settings::Copies() const {
    std::vector<std::wstring> copies{main.copy};
    for (const auto& [screen, wallpaper] : own) copies.push_back(wallpaper.copy);
    return copies;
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
