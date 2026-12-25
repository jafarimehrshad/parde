#include "clip.h"

#include <algorithm>

namespace {

// Missing from the MinGW headers.
constexpr GUID kNaluLengths = {0x19124e7c, 0xad4b, 0x465f, {0xbb, 0x18, 0x20, 0x18, 0x62, 0x87, 0xb6, 0xaf}};

constexpr uint64_t kMaxBytesInMemory = 200ull * 1024 * 1024;
constexpr DWORD kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
constexpr DWORD kAll = static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS);

uint64_t FileSize(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &data)) return 0;
    return (static_cast<uint64_t>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

// Copies a sample into a buffer of exactly the right size. The file reader's
// own buffers can be views of much larger blocks.
HRESULT CopySample(IMFSample* from, IMFSample** to) {
    ComPtr<IMFMediaBuffer> source;
    HRESULT hr = from->ConvertToContiguousBuffer(&source);
    if (FAILED(hr)) return hr;

    BYTE* bytes = nullptr;
    DWORD length = 0;
    hr = source->Lock(&bytes, nullptr, &length);
    if (FAILED(hr)) return hr;

    ComPtr<IMFMediaBuffer> buffer;
    hr = MFCreateMemoryBuffer(length, &buffer);
    BYTE* target = nullptr;
    if (SUCCEEDED(hr)) hr = buffer->Lock(&target, nullptr, nullptr);
    if (SUCCEEDED(hr)) {
        std::copy_n(bytes, length, target);
        buffer->Unlock();
        buffer->SetCurrentLength(length);
    }
    source->Unlock();
    if (FAILED(hr)) return hr;

    ComPtr<IMFSample> sample;
    hr = MFCreateSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    if (FAILED(hr)) return hr;

    LONGLONG duration = 0;
    if (SUCCEEDED(from->GetSampleDuration(&duration))) sample->SetSampleDuration(duration);
    UINT32 key = FALSE;
    if (SUCCEEDED(from->GetUINT32(MFSampleExtension_CleanPoint, &key))) {
        sample->SetUINT32(MFSampleExtension_CleanPoint, key);
    }
    // The clip's format promises this list with every frame, and GPU decoding
    // silently produces nothing without it.
    UINT32 bytesOfLengths = 0;
    if (SUCCEEDED(from->GetBlobSize(kNaluLengths, &bytesOfLengths)) && bytesOfLengths > 0) {
        std::vector<UINT8> lengths(bytesOfLengths);
        if (SUCCEEDED(from->GetBlob(kNaluLengths, lengths.data(), bytesOfLengths, nullptr))) {
            sample->SetBlob(kNaluLengths, lengths.data(), bytesOfLengths);
        }
    }
    *to = sample.Detach();
    return S_OK;
}

}  // namespace

bool Clip::Open(const std::wstring& path) {
    reader_.Reset();
    type_.Reset();
    frames_.clear();
    duration_ = 0;

    if (Failed(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader_), L"Opening the clip")) return false;
    reader_->SetStreamSelection(kAll, FALSE);
    if (Failed(reader_->SetStreamSelection(kVideo, TRUE), L"Finding a video stream")) return false;
    if (Failed(reader_->GetNativeMediaType(kVideo, 0, &type_), L"Reading the video format")) return false;

    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(reader_->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                    MF_PD_DURATION, &value))) {
        duration_ = static_cast<int64_t>(value.uhVal.QuadPart);
    }
    PropVariantClear(&value);

    const uint64_t size = FileSize(path);
    if (size <= kMaxBytesInMemory && !LoadIntoMemory()) return false;
    next_ = 0;
    loopStart_ = 0;
    Log(L"Clip open: %llu KB, %.2f s, %s", size / 1024, static_cast<double>(duration_) / kTicksPerSecond,
        InMemory() ? L"held in memory" : L"streamed from disk");
    return duration_ > 0;
}

HRESULT Clip::ReadFromFile(IMFSample** sample, bool* end) {
    *end = false;
    for (;;) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> read;
        const HRESULT hr = reader_->ReadSample(kVideo, 0, nullptr, &flags, &time, &read);
        if (FAILED(hr)) return hr;
        if (flags & MF_SOURCE_READERF_ERROR) return E_FAIL;
        if (read) {
            *sample = read.Detach();
            return S_OK;
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            *end = true;
            return S_OK;
        }
    }
}

bool Clip::LoadIntoMemory() {
    int64_t lastEnd = 0;
    for (;;) {
        ComPtr<IMFSample> read;
        bool end = false;
        if (Failed(ReadFromFile(&read, &end), L"Reading the clip")) return false;
        if (end) break;

        Frame frame;
        if (Failed(CopySample(read.Get(), &frame.sample), L"Copying a frame")) return false;
        LONGLONG time = 0, length = 0;
        read->GetSampleTime(&time);
        read->GetSampleDuration(&length);
        frame.time = time;
        lastEnd = std::max<int64_t>(lastEnd, time + length);
        frames_.push_back(std::move(frame));
    }
    reader_.Reset();
    if (frames_.empty()) {
        Log(L"The clip has no video frames");
        return false;
    }

    // Loop on the video's own length: the file can be longer because of sound.
    int64_t first = frames_.front().time;
    for (const Frame& frame : frames_) first = std::min(first, frame.time);
    for (Frame& frame : frames_) frame.time -= first;
    duration_ = lastEnd - first;
    return true;
}

HRESULT Clip::RewindFile() {
    PROPVARIANT start;
    PropVariantInit(&start);
    start.vt = VT_I8;
    start.hVal.QuadPart = 0;
    return reader_->SetCurrentPosition(GUID{}, start);
}

HRESULT Clip::Next(IMFSample** sample) {
    if (InMemory()) {
        if (next_ == frames_.size()) {
            next_ = 0;
            loopStart_ += duration_;
        }
        Frame& frame = frames_[next_++];
        frame.sample->SetSampleTime(loopStart_ + frame.time);
        return frame.sample.CopyTo(sample);
    }

    ComPtr<IMFSample> read;
    bool end = false;
    HRESULT hr = ReadFromFile(&read, &end);
    if (SUCCEEDED(hr) && end) {
        loopStart_ += duration_;
        hr = RewindFile();
        if (SUCCEEDED(hr)) hr = ReadFromFile(&read, &end);
        if (SUCCEEDED(hr) && end) hr = E_FAIL;
    }
    if (FAILED(hr)) return hr;

    LONGLONG time = 0;
    read->GetSampleTime(&time);
    read->SetSampleTime(loopStart_ + time);
    *sample = read.Detach();
    return S_OK;
}
