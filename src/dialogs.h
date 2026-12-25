#pragma once

#include "common.h"
#include "importer.h"

namespace dialogs {

// Lets the user pick a video. Returns an empty string when they change their mind.
std::wstring ChooseVideo(const std::wstring& current);

// Shows how far a conversion has come until `finished` is set, with a button to
// cancel it. Other messages of this thread are still handled meanwhile.
void ShowProgress(const std::wstring& video, importer::Progress& progress, const std::atomic<bool>& finished);

void ShowError(const std::wstring& title, const std::wstring& text);

}  // namespace dialogs
