#pragma once

#include "common.h"

#include <d3d11.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>

class Clip;

// Where the visible picture sits inside a decoded frame, and its colours.
struct FrameFormat {
    UINT32 codedWidth = 0;
    UINT32 codedHeight = 0;
    UINT32 width = 0;
    UINT32 height = 0;
    LONG stride = 0;
    bool bt601 = false;
    bool fullRange = false;
};

// Windows' own H.264 decoder, driven directly: compressed frames in, NV12
// pictures out. It runs on the CPU, or on the GPU's video engine when it is
// given a device.
class Decoder {
public:
    ~Decoder();

    // Pass a device for GPU decoding, or null to decode on the CPU.
    bool Open(Clip& clip, ID3D11Device* device);
    void Close();

    // The next picture, with its display time set on the sample.
    HRESULT Next(Clip& clip, IMFSample** picture);

    // Hands a shown picture back, so its memory is used again instead of being
    // allocated for every frame.
    void Recycle(ComPtr<IMFSample> picture);

    const FrameFormat& Format() const { return format_; }

private:
    HRESULT ChooseOutput();

    ComPtr<IMFTransform> transform_;
    ComPtr<IMFDXGIDeviceManager> manager_;
    ComPtr<IMFSample> spare_;
    FrameFormat format_;
    bool providesSamples_ = false;
    DWORD outputBytes_ = 0;
};
