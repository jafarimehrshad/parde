#include "dialogs.h"

#include <commctrl.h>
#include <shlwapi.h>
#include <shobjidl.h>

namespace {

struct ProgressState {
    importer::Progress* progress;
    const std::atomic<bool>* finished;
};

HRESULT CALLBACK OnProgress(HWND dialog, UINT message, WPARAM wParam, LPARAM, LONG_PTR data) {
    auto* state = reinterpret_cast<ProgressState*>(data);
    switch (message) {
        case TDN_CREATED:
            SetForegroundWindow(dialog);
            break;
        case TDN_TIMER:
            if (*state->finished) {
                SendMessageW(dialog, TDM_CLICK_BUTTON, IDCANCEL, 0);
            } else {
                SendMessageW(dialog, TDM_SET_PROGRESS_BAR_POS, static_cast<WPARAM>(state->progress->percent.load()), 0);
            }
            break;
        case TDN_BUTTON_CLICKED:
            // Stay open until the converter has really stopped.
            if (wParam == IDCANCEL && !*state->finished) {
                state->progress->cancel = true;
                SendMessageW(dialog, TDM_ENABLE_BUTTON, IDCANCEL, FALSE);
                return S_FALSE;
            }
            break;
    }
    return S_OK;
}

}  // namespace

std::wstring dialogs::ChooseVideo(const std::wstring& title, const std::wstring& current) {
    ComPtr<IFileOpenDialog> dialog;
    if (Failed(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)),
               L"Opening the file picker")) {
        return {};
    }
    const COMDLG_FILTERSPEC types[] = {{L"Videos", L"*.mp4;*.m4v;*.mov;*.mkv;*.webm;*.avi;*.wmv"},
                                       {L"All files", L"*.*"}};
    dialog->SetFileTypes(ARRAYSIZE(types), types);
    dialog->SetTitle(title.c_str());
    dialog->SetOkButtonLabel(L"Use as wallpaper");
    FILEOPENDIALOGOPTIONS options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_FORCEFILESYSTEM | FOS_FILEMUSTEXIST);

    ComPtr<IShellItem> folder;
    if (!current.empty()) {
        const std::wstring parent = current.substr(0, current.find_last_of(L'\\'));
        if (SUCCEEDED(SHCreateItemFromParsingName(parent.c_str(), nullptr, IID_PPV_ARGS(&folder)))) {
            dialog->SetFolder(folder.Get());
        }
    }

    ComPtr<IShellItem> chosen;
    PWSTR path = nullptr;
    if (dialog->Show(nullptr) != S_OK || FAILED(dialog->GetResult(&chosen)) ||
        FAILED(chosen->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
        return {};
    }
    const std::wstring result = path;
    CoTaskMemFree(path);
    return result;
}

void dialogs::ShowProgress(const std::wstring& video, importer::Progress& progress,
                           const std::atomic<bool>& finished) {
    ProgressState state{&progress, &finished};
    const std::wstring name = PathFindFileNameW(video.c_str());

    TASKDIALOGCONFIG config{sizeof(config)};
    config.hInstance = GetModuleHandleW(nullptr);
    config.dwFlags = TDF_SHOW_PROGRESS_BAR | TDF_CALLBACK_TIMER | TDF_CAN_BE_MINIMIZED | TDF_SIZE_TO_CONTENT;
    config.dwCommonButtons = TDCBF_CANCEL_BUTTON;
    config.pszWindowTitle = L"Parde";
    config.pszMainIcon = MAKEINTRESOURCEW(1);
    config.pszMainInstruction = L"Preparing your wallpaper";
    config.pszContent = name.c_str();
    config.pszExpandedInformation =
        L"Parde makes a small copy that fits your screen and plays that, which is what keeps it light. This happens "
        L"once for each video. Your file is not changed.";
    config.pfCallback = OnProgress;
    config.lpCallbackData = reinterpret_cast<LONG_PTR>(&state);
    if (Failed(TaskDialogIndirect(&config, nullptr, nullptr, nullptr), L"Showing the progress")) {
        while (!finished) Sleep(50);
    }
}

void dialogs::ShowError(const std::wstring& title, const std::wstring& text) {
    TASKDIALOGCONFIG config{sizeof(config)};
    config.dwFlags = TDF_ALLOW_DIALOG_CANCELLATION | TDF_SIZE_TO_CONTENT;
    config.dwCommonButtons = TDCBF_CLOSE_BUTTON;
    config.pszWindowTitle = L"Parde";
    config.pszMainIcon = TD_WARNING_ICON;
    config.pszMainInstruction = title.c_str();
    config.pszContent = text.c_str();
    TaskDialogIndirect(&config, nullptr, nullptr, nullptr);
}
