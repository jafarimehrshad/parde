#pragma once

#include "common.h"

#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <vector>

// The compressed frames of a video, handed out in an endless loop.
//
// A short clip is read into memory once, so looping never seeks or touches the
// disk. A long one is streamed. Nothing is decoded here.
class Clip {
public:
    bool Open(const std::wstring& path);

    // The next compressed frame. Its time keeps rising across loops.
    HRESULT Next(IMFSample** sample);

    IMFMediaType* Type() const { return type_.Get(); }
    bool InMemory() const { return !frames_.empty(); }

private:
    struct Frame {
        ComPtr<IMFSample> sample;
        int64_t time = 0;
    };

    HRESULT ReadFromFile(IMFSample** sample, bool* end);
    bool LoadIntoMemory();
    HRESULT RewindFile();

    ComPtr<IMFSourceReader> reader_;
    ComPtr<IMFMediaType> type_;
    std::vector<Frame> frames_;
    size_t next_ = 0;
    int64_t duration_ = 0;    // length of one pass
    int64_t loopStart_ = 0;   // time at which the current pass began
};
