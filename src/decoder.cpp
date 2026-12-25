#include "decoder.h"

#include "clip.h"

#include <codecapi.h>
#include <mferror.h>
#include <strmif.h>
#include <wmcodecdsp.h>

// The MinGW headers declare this interface without its identifier.
__CRT_UUID_DECL(ICodecAPI, 0x901db4c7, 0x31ce, 0x41a2, 0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda)

namespace {

void SetCodecValue(ICodecAPI* codec, const GUID& key, ULONG number) {
    VARIANT value;
    VariantInit(&value);
    value.vt = VT_UI4;
    value.ulVal = number;
    codec->SetValue(&key, &value);
}

}  // namespace

Decoder::~Decoder() { Close(); }

void Decoder::Close() {
    if (transform_) {
        transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        if (manager_) transform_->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER, 0);
    }
    transform_.Reset();
    manager_.Reset();
    spare_.Reset();
}

bool Decoder::Open(Clip& clip, ID3D11Device* device) {
    Close();

    GUID subtype{};
    clip.Type()->GetGUID(MF_MT_SUBTYPE, &subtype);
    if (subtype != MFVideoFormat_H264) {
        Log(L"The clip is not H.264");
        return false;
    }
    if (Failed(CoCreateInstance(CLSID_CMSH264DecoderMFT, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&transform_)),
               L"Creating the decoder")) {
        return false;
    }

    ComPtr<ICodecAPI> codec;
    if (SUCCEEDED(transform_.As(&codec))) {
        SetCodecValue(codec.Get(), CODECAPI_AVDecVideoAcceleration_H264, device ? 1 : 0);
        // Without this the decoder keeps about 30 pictures in memory at a time.
        SetCodecValue(codec.Get(), CODECAPI_AVLowLatencyMode, 1);
    }

    if (device) {
        UINT token = 0;
        if (Failed(MFCreateDXGIDeviceManager(&token, &manager_), L"Creating the device manager")) return false;
        if (Failed(manager_->ResetDevice(device, token), L"Sharing the graphics device")) return false;
        if (Failed(transform_->ProcessMessage(MFT_MESSAGE_SET_D3D_MANAGER,
                                              reinterpret_cast<ULONG_PTR>(manager_.Get())),
                   L"Turning on GPU decoding")) {
            return false;
        }
        // The compositor reads the decoder's own textures.
        ComPtr<IMFAttributes> attributes;
        if (SUCCEEDED(transform_->GetOutputStreamAttributes(0, &attributes))) {
            attributes->SetUINT32(MF_SA_D3D11_BINDFLAGS, D3D11_BIND_DECODER | D3D11_BIND_SHADER_RESOURCE);
        }
    }

    if (Failed(transform_->SetInputType(0, clip.Type(), 0), L"Setting the decoder's input")) return false;
    if (Failed(ChooseOutput(), L"Setting the decoder's output")) return false;
    transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    transform_->ProcessMessage(MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    return true;
}

HRESULT Decoder::ChooseOutput() {
    for (DWORD i = 0;; ++i) {
        ComPtr<IMFMediaType> type;
        HRESULT hr = transform_->GetOutputAvailableType(0, i, &type);
        if (FAILED(hr)) return hr;
        GUID subtype{};
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        if (subtype != MFVideoFormat_NV12) continue;

        hr = transform_->SetOutputType(0, type.Get(), 0);
        if (FAILED(hr)) return hr;

        FrameFormat format;
        MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &format.codedWidth, &format.codedHeight);
        format.width = format.codedWidth;
        format.height = format.codedHeight;
        MFVideoArea area{};
        if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area),
                                    nullptr))) {
            format.width = area.Area.cx;
            format.height = area.Area.cy;
        }
        UINT32 stride = 0;
        format.stride = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) ? static_cast<LONG>(stride)
                                                                                  : static_cast<LONG>(format.codedWidth);
        UINT32 matrix = MFVideoTransferMatrix_BT709;
        type->GetUINT32(MF_MT_YUV_MATRIX, &matrix);
        format.bt601 = matrix == MFVideoTransferMatrix_BT601;
        UINT32 range = MFNominalRange_16_235;
        type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range);
        format.fullRange = range == MFNominalRange_0_255;
        format_ = format;

        MFT_OUTPUT_STREAM_INFO info{};
        hr = transform_->GetOutputStreamInfo(0, &info);
        if (FAILED(hr)) return hr;
        providesSamples_ =
            (info.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
        outputBytes_ = info.cbSize;
        spare_.Reset();
        return S_OK;
    }
}

HRESULT Decoder::Next(Clip& clip, IMFSample** picture) {
    ComPtr<IMFSample> own = std::move(spare_);
    for (;;) {
        MFT_OUTPUT_DATA_BUFFER output{};
        if (!providesSamples_) {
            if (!own) {
                ComPtr<IMFMediaBuffer> buffer;
                HRESULT hr = MFCreateAlignedMemoryBuffer(outputBytes_, MF_64_BYTE_ALIGNMENT, &buffer);
                if (SUCCEEDED(hr)) hr = MFCreateSample(&own);
                if (SUCCEEDED(hr)) hr = own->AddBuffer(buffer.Get());
                if (FAILED(hr)) return hr;
            }
            output.pSample = own.Get();
        }

        DWORD status = 0;
        HRESULT hr = transform_->ProcessOutput(0, 1, &output, &status);
        if (output.pEvents) output.pEvents->Release();

        if (hr == S_OK) {
            if (providesSamples_) {
                *picture = output.pSample;  // already holds a reference for us
            } else {
                *picture = own.Detach();
            }
            return S_OK;
        }
        if (providesSamples_ && output.pSample) output.pSample->Release();

        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            hr = ChooseOutput();
            if (FAILED(hr)) return hr;
            own.Reset();
            continue;
        }
        if (hr != MF_E_TRANSFORM_NEED_MORE_INPUT) return hr;

        ComPtr<IMFSample> compressed;
        hr = clip.Next(&compressed);
        if (FAILED(hr)) return hr;
        hr = transform_->ProcessInput(0, compressed.Get(), 0);
        if (FAILED(hr)) return hr;
    }
}

void Decoder::Recycle(ComPtr<IMFSample> picture) {
    if (providesSamples_ || !picture) return;
    // The decoder refuses a buffer that still claims to hold something.
    ComPtr<IMFMediaBuffer> buffer;
    if (FAILED(picture->GetBufferByIndex(0, &buffer)) || FAILED(buffer->SetCurrentLength(0))) return;
    spare_ = std::move(picture);
}
