#pragma once

#include "common.h"

#include <atomic>

// Converts a video once into a small copy that is cheap to play for ever: the
// size of the screen, a modest frame rate, no sound, and encoded so that
// decoding it takes little work. The original file is only read.
namespace importer {

// How a video is placed on a screen of another shape or size.
enum class Layout : UINT {
    Fill,     // covers the screen; what does not fit is cut off
    Fit,      // all of the video, with black bars
    Stretch,  // covers the screen by changing the video's shape
    Crop,     // not resized: the middle of the video, or bars around a small one
};

struct Request {
    std::wstring source;
    std::wstring target;
    UINT width = 0;   // of the screen
    UINT height = 0;
    UINT fps = 24;    // at most; a slower video keeps its own rate
    Layout layout = Layout::Fill;
};

enum class Result { Done, Cancelled, Failed };

struct Progress {
    std::atomic<int> percent{0};
    std::atomic<bool> cancel{false};
};

// Runs on the calling thread and can take a while. On failure, `reason` is a
// sentence for the user.
Result Convert(const Request& request, Progress& progress, std::wstring* reason);

// The file that holds the converted copy of a video. It is different when the
// video, the screen, the frame rate or the layout changes.
std::wstring CopyPath(const std::wstring& source, UINT width, UINT height, UINT fps, Layout layout);

// Deletes converted copies of every video except this one.
void DeleteOtherCopies(const std::wstring& source);

}  // namespace importer
