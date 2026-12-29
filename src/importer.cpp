#include "importer.h"

#include "graphics.h"

#include <codecapi.h>
#include <d3d11_1.h>
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

#include <algorithm>
#include <cstring>

namespace {

constexpr DWORD kVideo = static_cast<DWORD>(MF_SOURCE_READER_FIRST_VIDEO_STREAM);

// Raise this when the way videos are converted changes, so old copies are remade.
constexpr uint64_t kRecipe = 1;

struct Source {
    ComPtr<IMFSourceReader> reader;
    UINT width = 0;        // of the visible picture
    UINT height = 0;
    UINT textureWidth = 0; // of the decoded frame, which can have padding
    UINT textureHeight = 0;
    LONG stride = 0;
    bool tenBit = false;
    UINT rotation = 0;     // degrees, as phones store it
    UINT32 rate = 30, rateScale = 1;
    int64_t duration = 0;
    DXGI_COLOR_SPACE_TYPE colours = DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
};

DXGI_COLOR_SPACE_TYPE ColoursOf(IMFMediaType* type, UINT height) {
    UINT32 matrix = height > 576 ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601;
    UINT32 transfer = MFVideoTransFunc_709;
    UINT32 range = MFNominalRange_16_235;
    type->GetUINT32(MF_MT_YUV_MATRIX, &matrix);
    type->GetUINT32(MF_MT_TRANSFER_FUNCTION, &transfer);
    type->GetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, &range);
    const bool full = range == MFNominalRange_0_255;
    if (matrix == MFVideoTransferMatrix_BT601) {
        return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P601 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601;
    }
    if (matrix == MFVideoTransferMatrix_BT2020_10 || matrix == MFVideoTransferMatrix_BT2020_12) {
        if (transfer == MFVideoTransFunc_2084) return DXGI_COLOR_SPACE_YCBCR_STUDIO_G2084_LEFT_P2020;
        return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P2020 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P2020;
    }
    return full ? DXGI_COLOR_SPACE_YCBCR_FULL_G22_LEFT_P709 : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709;
}

HRESULT ReadDecodedFormat(Source& source) {
    ComPtr<IMFMediaType> type;
    HRESULT hr = source.reader->GetCurrentMediaType(kVideo, &type);
    if (FAILED(hr)) return hr;
    UINT32 width = 0, height = 0;
    hr = MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
    if (FAILED(hr)) return hr;
    source.textureWidth = source.width = width;
    source.textureHeight = source.height = height;
    MFVideoArea area{};
    if (SUCCEEDED(type->GetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<UINT8*>(&area), sizeof(area),
                                nullptr))) {
        source.width = area.Area.cx;
        source.height = area.Area.cy;
    }
    GUID subtype{};
    type->GetGUID(MF_MT_SUBTYPE, &subtype);
    source.tenBit = subtype == MFVideoFormat_P010;
    UINT32 stride = 0;
    source.stride = SUCCEEDED(type->GetUINT32(MF_MT_DEFAULT_STRIDE, &stride)) && stride
                        ? std::abs(static_cast<LONG>(stride))
                        : static_cast<LONG>(width * (source.tenBit ? 2 : 1));
    source.colours = ColoursOf(type.Get(), source.height);
    return S_OK;
}

// Some files, WebM above all, state a wrong frame rate or none. This reads when
// the first frames are due, without decoding them.
void MeasureRate(const std::wstring& path, Source& source) {
    ComPtr<IMFSourceReader> reader;
    if (FAILED(MFCreateSourceReaderFromURL(path.c_str(), nullptr, &reader))) return;
    reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    reader->SetStreamSelection(kVideo, TRUE);
    int64_t earliest = INT64_MAX, latest = INT64_MIN;
    int frames = 0;
    while (frames < 120) {
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(kVideo, 0, nullptr, &flags, &time, &sample))) return;
        if (flags & (MF_SOURCE_READERF_ENDOFSTREAM | MF_SOURCE_READERF_ERROR)) break;
        if (!sample) continue;
        earliest = std::min<int64_t>(earliest, time);
        latest = std::max<int64_t>(latest, time);
        ++frames;
    }
    if (frames < 10 || latest <= earliest) return;
    const double measured = double(frames - 1) * kTicksPerSecond / double(latest - earliest);
    const double stated = double(source.rate) / source.rateScale;
    if (measured > stated * 0.97 && measured < stated * 1.03) return;
    Log(L"The file says %.2f fps, but it is %.2f", stated, measured);
    source.rate = static_cast<UINT32>(measured * 1000 + 0.5);
    source.rateScale = 1000;
}

HRESULT OpenSource(const std::wstring& path, ID3D11Device* device, Source& source) {
    UINT token = 0;
    ComPtr<IMFDXGIDeviceManager> manager;
    HRESULT hr = MFCreateDXGIDeviceManager(&token, &manager);
    if (SUCCEEDED(hr)) hr = manager->ResetDevice(device, token);
    ComPtr<IMFAttributes> attributes;
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&attributes, 2);
    if (SUCCEEDED(hr)) hr = attributes->SetUnknown(MF_SOURCE_READER_D3D_MANAGER, manager.Get());
    if (SUCCEEDED(hr)) hr = attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE);
    if (SUCCEEDED(hr)) hr = MFCreateSourceReaderFromURL(path.c_str(), attributes.Get(), &source.reader);
    if (FAILED(hr)) return hr;

    source.reader->SetStreamSelection(static_cast<DWORD>(MF_SOURCE_READER_ALL_STREAMS), FALSE);
    hr = source.reader->SetStreamSelection(kVideo, TRUE);
    ComPtr<IMFMediaType> native;
    if (SUCCEEDED(hr)) hr = source.reader->GetNativeMediaType(kVideo, 0, &native);
    if (FAILED(hr)) return hr;

    UINT32 rate = 0, scale = 0, rotation = 0;
    if (SUCCEEDED(MFGetAttributeRatio(native.Get(), MF_MT_FRAME_RATE, &rate, &scale)) && rate && scale) {
        source.rate = rate;
        source.rateScale = scale;
    }
    if (SUCCEEDED(native->GetUINT32(MF_MT_VIDEO_ROTATION, &rotation))) source.rotation = rotation % 360;
    MeasureRate(path, source);

    PROPVARIANT value;
    PropVariantInit(&value);
    if (SUCCEEDED(source.reader->GetPresentationAttribute(static_cast<DWORD>(MF_SOURCE_READER_MEDIASOURCE),
                                                          MF_PD_DURATION, &value))) {
        source.duration = static_cast<int64_t>(value.uhVal.QuadPart);
    }
    PropVariantClear(&value);

    // Ten-bit videos decode to P010, everything else to NV12.
    for (const GUID& format : {MFVideoFormat_NV12, MFVideoFormat_P010}) {
        ComPtr<IMFMediaType> wanted;
        hr = MFCreateMediaType(&wanted);
        if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
        if (SUCCEEDED(hr)) hr = wanted->SetGUID(MF_MT_SUBTYPE, format);
        if (SUCCEEDED(hr)) hr = source.reader->SetCurrentMediaType(kVideo, nullptr, wanted.Get());
        if (SUCCEEDED(hr)) return ReadDecodedFormat(source);
    }
    return hr;
}

// Which part of the video goes where on the screen.
struct Placement {
    RECT source;
    RECT target;
};

// The middle of an area, with even edges because colour is stored for 2x2 pixels.
RECT Middle(UINT areaWidth, UINT areaHeight, UINT width, UINT height) {
    width = std::clamp(width & ~1u, 2u, areaWidth);
    height = std::clamp(height & ~1u, 2u, areaHeight);
    const LONG left = static_cast<LONG>((areaWidth - width) / 2 & ~1u);
    const LONG top = static_cast<LONG>((areaHeight - height) / 2 & ~1u);
    return {left, top, left + static_cast<LONG>(width), top + static_cast<LONG>(height)};
}

Placement Place(importer::Layout layout, UINT width, UINT height, UINT screenWidth, UINT screenHeight) {
    const RECT video{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    const RECT screen{0, 0, static_cast<LONG>(screenWidth), static_cast<LONG>(screenHeight)};
    switch (layout) {
        case importer::Layout::Fit: {
            const double scale = std::min(double(screenWidth) / width, double(screenHeight) / height);
            return {video, Middle(screenWidth, screenHeight, static_cast<UINT>(width * scale + 0.5),
                                  static_cast<UINT>(height * scale + 0.5))};
        }
        case importer::Layout::Stretch:
            return {video, screen};
        case importer::Layout::Crop: {
            const UINT shownWidth = std::min(width, screenWidth);
            const UINT shownHeight = std::min(height, screenHeight);
            return {Middle(width, height, shownWidth, shownHeight),
                    Middle(screenWidth, screenHeight, shownWidth, shownHeight)};
        }
        default:
            return {graphics::CropToFill(width, height, screenWidth, screenHeight), screen};
    }
}

// Crops, scales and recolours decoded frames on the GPU's video hardware.
class Scaler {
public:
    HRESULT Open(ID3D11Device* device, ID3D11DeviceContext* context, const Source& source, UINT width, UINT height,
                 importer::Layout layout);
    // Writes one NV12 frame of width x height, without padding.
    HRESULT Run(IMFSample* frame, const Source& source, BYTE* pixels);

private:
    HRESULT ToTexture(IMFSample* frame, const Source& source, ComPtr<ID3D11Texture2D>* texture, UINT* slice);

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<ID3D11VideoDevice> videoDevice_;
    ComPtr<ID3D11VideoContext> videoContext_;
    ComPtr<ID3D11VideoProcessorEnumerator> enumerator_;
    ComPtr<ID3D11VideoProcessor> processor_;
    ComPtr<ID3D11Texture2D> output_;
    ComPtr<ID3D11VideoProcessorOutputView> outputView_;
    ComPtr<ID3D11Texture2D> readback_;
    ComPtr<ID3D11Texture2D> uploaded_;  // only for videos the GPU cannot decode
    UINT width_ = 0;
    UINT height_ = 0;
};

HRESULT Scaler::Open(ID3D11Device* device, ID3D11DeviceContext* context, const Source& source, UINT width,
                     UINT height, importer::Layout layout) {
    device_ = device;
    context_ = context;
    width_ = width;
    height_ = height;
    HRESULT hr = device_.As(&videoDevice_);
    if (SUCCEEDED(hr)) hr = context_.As(&videoContext_);

    D3D11_VIDEO_PROCESSOR_CONTENT_DESC content{};
    content.InputFrameFormat = D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE;
    content.InputFrameRate = content.OutputFrameRate = {30, 1};
    content.InputWidth = source.textureWidth;
    content.InputHeight = source.textureHeight;
    content.OutputWidth = width;
    content.OutputHeight = height;
    content.Usage = D3D11_VIDEO_USAGE_OPTIMAL_QUALITY;
    if (SUCCEEDED(hr)) hr = videoDevice_->CreateVideoProcessorEnumerator(&content, &enumerator_);
    if (SUCCEEDED(hr)) hr = videoDevice_->CreateVideoProcessor(enumerator_.Get(), 0, &processor_);

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
    desc.Format = DXGI_FORMAT_NV12;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET;
    if (SUCCEEDED(hr)) hr = device_->CreateTexture2D(&desc, nullptr, &output_);
    desc.BindFlags = 0;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (SUCCEEDED(hr)) hr = device_->CreateTexture2D(&desc, nullptr, &readback_);
    const D3D11_VIDEO_PROCESSOR_OUTPUT_VIEW_DESC view{D3D11_VPOV_DIMENSION_TEXTURE2D, {{0}}};
    if (SUCCEEDED(hr)) {
        hr = videoDevice_->CreateVideoProcessorOutputView(output_.Get(), enumerator_.Get(), &view, &outputView_);
    }
    if (FAILED(hr)) return hr;

    // Work out the place for the picture as it is seen, then turn it back.
    const bool sideways = source.rotation == 90 || source.rotation == 270;
    auto [part, place] = sideways ? Place(layout, source.height, source.width, width, height)
                                  : Place(layout, source.width, source.height, width, height);
    if (sideways) part = {part.top, part.left, part.bottom, part.right};
    const RECT whole{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
    videoContext_->VideoProcessorSetStreamFrameFormat(processor_.Get(), 0, D3D11_VIDEO_FRAME_FORMAT_PROGRESSIVE);
    videoContext_->VideoProcessorSetStreamAutoProcessingMode(processor_.Get(), 0, FALSE);
    videoContext_->VideoProcessorSetStreamSourceRect(processor_.Get(), 0, TRUE, &part);
    videoContext_->VideoProcessorSetStreamDestRect(processor_.Get(), 0, TRUE, &place);
    videoContext_->VideoProcessorSetOutputTargetRect(processor_.Get(), TRUE, &whole);
    D3D11_VIDEO_COLOR black{};
    black.RGBA = {0.0f, 0.0f, 0.0f, 1.0f};
    videoContext_->VideoProcessorSetOutputBackgroundColor(processor_.Get(), FALSE, &black);
    if (source.rotation) {
        const auto turn = static_cast<D3D11_VIDEO_PROCESSOR_ROTATION>(source.rotation / 90);
        videoContext_->VideoProcessorSetStreamRotation(processor_.Get(), 0, TRUE, turn);
    }
    ComPtr<ID3D11VideoContext1> colour;
    if (SUCCEEDED(videoContext_.As(&colour))) {
        colour->VideoProcessorSetStreamColorSpace1(processor_.Get(), 0, source.colours);
        colour->VideoProcessorSetOutputColorSpace1(processor_.Get(), DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709);
    }
    return S_OK;
}

HRESULT Scaler::ToTexture(IMFSample* frame, const Source& source, ComPtr<ID3D11Texture2D>* texture, UINT* slice) {
    *texture = graphics::TextureOf(frame, slice);
    if (*texture) return S_OK;

    if (!uploaded_) {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = source.textureWidth;
        desc.Height = source.textureHeight;
        desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
        desc.Format = source.tenBit ? DXGI_FORMAT_P010 : DXGI_FORMAT_NV12;
        const HRESULT hr = device_->CreateTexture2D(&desc, nullptr, &uploaded_);
        if (FAILED(hr)) return hr;
    }
    ComPtr<IMFMediaBuffer> buffer;
    BYTE* pixels = nullptr;
    HRESULT hr = frame->ConvertToContiguousBuffer(&buffer);
    if (SUCCEEDED(hr)) hr = buffer->Lock(&pixels, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    context_->UpdateSubresource(uploaded_.Get(), 0, nullptr, pixels, source.stride, 0);
    buffer->Unlock();
    *texture = uploaded_;
    *slice = 0;
    return S_OK;
}

HRESULT Scaler::Run(IMFSample* frame, const Source& source, BYTE* pixels) {
    ComPtr<ID3D11Texture2D> texture;
    UINT slice = 0;
    HRESULT hr = ToTexture(frame, source, &texture, &slice);
    if (FAILED(hr)) return hr;

    D3D11_VIDEO_PROCESSOR_INPUT_VIEW_DESC view{};
    view.ViewDimension = D3D11_VPIV_DIMENSION_TEXTURE2D;
    view.Texture2D.ArraySlice = slice;
    ComPtr<ID3D11VideoProcessorInputView> input;
    hr = videoDevice_->CreateVideoProcessorInputView(texture.Get(), enumerator_.Get(), &view, &input);
    if (FAILED(hr)) return hr;

    D3D11_VIDEO_PROCESSOR_STREAM stream{};
    stream.Enable = TRUE;
    stream.pInputSurface = input.Get();
    hr = videoContext_->VideoProcessorBlt(processor_.Get(), outputView_.Get(), 0, 1, &stream);
    if (FAILED(hr)) return hr;

    context_->CopyResource(readback_.Get(), output_.Get());
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context_->Map(readback_.Get(), 0, D3D11_MAP_READ, 0, &mapped);
    if (FAILED(hr)) return hr;
    const auto* from = static_cast<const BYTE*>(mapped.pData);
    for (UINT y = 0; y < height_ + height_ / 2; ++y) {
        std::memcpy(pixels + size_t(y) * width_, from + size_t(y) * mapped.RowPitch, width_);
    }
    context_->Unmap(readback_.Get(), 0);
    return S_OK;
}

HRESULT DescribeOutput(IMFMediaType* type, const GUID& subtype, UINT width, UINT height, UINT32 rate, UINT32 scale) {
    HRESULT hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, subtype);
    if (SUCCEEDED(hr)) hr = MFSetAttributeSize(type, MF_MT_FRAME_SIZE, width, height);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(type, MF_MT_FRAME_RATE, rate, scale);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(type, MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_TRANSFER_FUNCTION, MFVideoTransFunc_709);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235);
    return hr;
}

HRESULT OpenWriter(const std::wstring& path, UINT width, UINT height, UINT32 rate, UINT32 scale,
                   ComPtr<IMFSinkWriter>* writer, DWORD* stream) {
    ComPtr<IMFAttributes> attributes;
    HRESULT hr = MFCreateAttributes(&attributes, 1);
    if (SUCCEEDED(hr)) hr = attributes->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4);
    if (SUCCEEDED(hr)) hr = MFCreateSinkWriterFromURL(path.c_str(), nullptr, attributes.Get(), writer->ReleaseAndGetAddressOf());

    // The Baseline profile leaves out the parts of H.264 that cost the most to
    // decode. The bit rate hardly matters for that, so it favours the picture.
    ComPtr<IMFMediaType> output;
    const double pixelsPerSecond = double(width) * height * rate / scale;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&output);
    if (SUCCEEDED(hr)) hr = DescribeOutput(output.Get(), MFVideoFormat_H264, width, height, rate, scale);
    if (SUCCEEDED(hr)) hr = output->SetUINT32(MF_MT_AVG_BITRATE, static_cast<UINT32>(pixelsPerSecond * 0.14));
    if (SUCCEEDED(hr)) hr = output->SetUINT32(MF_MT_MPEG2_PROFILE, eAVEncH264VProfile_Base);
    if (SUCCEEDED(hr)) hr = (*writer)->AddStream(output.Get(), stream);

    ComPtr<IMFMediaType> input;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&input);
    if (SUCCEEDED(hr)) hr = DescribeOutput(input.Get(), MFVideoFormat_NV12, width, height, rate, scale);
    if (SUCCEEDED(hr)) hr = input->SetUINT32(MF_MT_DEFAULT_STRIDE, width);

    ComPtr<IMFAttributes> encoder;
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&encoder, 5);
    if (SUCCEEDED(hr)) {
        encoder->SetUINT32(CODECAPI_AVEncCommonRateControlMode, eAVEncCommonRateControlMode_UnconstrainedVBR);
        encoder->SetUINT32(CODECAPI_AVEncCommonQualityVsSpeed, 100);
        encoder->SetUINT32(CODECAPI_AVEncMPVDefaultBPictureCount, 0);
        encoder->SetUINT32(CODECAPI_AVEncMPVGOPSize, 600);
        encoder->SetUINT32(CODECAPI_AVEncH264CABACEnable, FALSE);
        hr = (*writer)->SetInputMediaType(*stream, input.Get(), encoder.Get());
    }
    if (SUCCEEDED(hr)) hr = (*writer)->BeginWriting();
    return hr;
}

std::wstring Explain(HRESULT hr) {
    switch (hr) {
        case MF_E_UNSUPPORTED_BYTESTREAM_TYPE:
        case MF_E_INVALIDMEDIATYPE:
        case MF_E_TOPO_CODEC_NOT_FOUND:
        case MF_E_INVALID_FORMAT:
            return L"Windows can't open this kind of video. An MP4 file with ordinary H.264 video usually works.";
        case HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND):
        case HRESULT_FROM_WIN32(ERROR_PATH_NOT_FOUND):
            return L"The video file is no longer there.";
        case HRESULT_FROM_WIN32(ERROR_DISK_FULL):
            return L"There is not enough free space for the converted copy.";
        case MF_E_INVALIDSTREAMNUMBER:
            return L"This file has no video in it.";
    }
    wchar_t text[160];
    _snwprintf_s(text, _TRUNCATE, L"The video could not be converted (error 0x%08X).", static_cast<unsigned>(hr));
    return text;
}

class Job {
public:
    explicit Job(const importer::Request& request, importer::Progress& progress)
        : request_(request), progress_(progress), part_(request.target + L".part") {}

    HRESULT Run();
    const std::wstring& PartPath() const { return part_; }

private:
    HRESULT Write(IMFSample* frame);

    const importer::Request& request_;
    importer::Progress& progress_;
    std::wstring part_;
    Source source_;
    Scaler scaler_;
    ComPtr<IMFSinkWriter> writer_;
    DWORD stream_ = 0;
    UINT width_ = 0, height_ = 0;
    UINT32 rate_ = 24, rateScale_ = 1;
    int64_t written_ = 0;
};

HRESULT Job::Write(IMFSample* frame) {
    const DWORD bytes = width_ * height_ * 3 / 2;
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFSample> sample;
    BYTE* pixels = nullptr;
    HRESULT hr = MFCreateMemoryBuffer(bytes, &buffer);
    if (SUCCEEDED(hr)) hr = buffer->Lock(&pixels, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    hr = scaler_.Run(frame, source_, pixels);
    buffer->Unlock();
    if (SUCCEEDED(hr)) hr = buffer->SetCurrentLength(bytes);
    if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    if (FAILED(hr)) return hr;

    const auto timeOf = [&](int64_t n) { return n * kTicksPerSecond * rateScale_ / rate_; };
    sample->SetSampleTime(timeOf(written_));
    sample->SetSampleDuration(timeOf(written_ + 1) - timeOf(written_));
    ++written_;
    return writer_->WriteSample(stream_, sample.Get());
}

HRESULT Job::Run() {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    if (!graphics::OpenDisplayGpu(request_.screen, &device, &context)) return E_FAIL;
    HRESULT hr = OpenSource(request_.source, device.Get(), source_);
    if (FAILED(hr)) return hr;

    width_ = request_.width & ~1u;
    height_ = request_.height & ~1u;
    if (uint64_t(source_.rate) < uint64_t(request_.fps) * source_.rateScale) {
        rate_ = source_.rate;
        rateScale_ = source_.rateScale;
    } else {
        rate_ = request_.fps;
        rateScale_ = 1;
    }
    Log(L"Converting %ux%u at %.2f fps to %ux%u at %.2f fps", source_.width, source_.height,
        double(source_.rate) / source_.rateScale, width_, height_, double(rate_) / rateScale_);

    // The decoder can correct its output size with the first frame, so the
    // scaler waits for that.
    bool ready = false;
    int64_t first = -1;
    int64_t lastEnd = 0;
    ComPtr<IMFSample> current;
    for (;;) {
        if (progress_.cancel) return HRESULT_FROM_WIN32(ERROR_CANCELLED);
        DWORD flags = 0;
        LONGLONG time = 0;
        ComPtr<IMFSample> frame;
        hr = source_.reader->ReadSample(kVideo, 0, nullptr, &flags, &time, &frame);
        // Failing on the very first frame means that Windows has no decoder for it.
        if (FAILED(hr)) return first < 0 ? MF_E_INVALID_FORMAT : hr;
        if (flags & MF_SOURCE_READERF_ERROR) return MF_E_INVALID_FORMAT;
        if (flags & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
            hr = ReadDecodedFormat(source_);
            if (FAILED(hr)) return hr;
            ready = false;
        }
        const bool end = (flags & MF_SOURCE_READERF_ENDOFSTREAM) != 0;
        if (!frame && !end) continue;
        if (frame) {
            if (first < 0) first = time;
            LONGLONG length = 0;
            frame->GetSampleDuration(&length);
            if (length <= 0) length = kTicksPerSecond * source_.rateScale / source_.rate;
            lastEnd = time + length;
        }

        // Each output frame shows the source frame that is on screen at the
        // middle of its time, so drop or repeat as needed.
        const auto middle = [&] {
            return first + (2 * written_ + 1) * kTicksPerSecond * rateScale_ / (2 * int64_t(rate_));
        };
        // At the end, go by the last frame: the sound can be longer than the video.
        const int64_t until = end ? lastEnd : time;
        while (current && middle() < until) {
            if (!ready) {
                scaler_ = Scaler();
                hr = scaler_.Open(device.Get(), context.Get(), source_, width_, height_, request_.layout);
                if (SUCCEEDED(hr) && !writer_) {
                    hr = OpenWriter(part_, width_, height_, rate_, rateScale_, &writer_, &stream_);
                }
                if (FAILED(hr)) return hr;
                ready = true;
            }
            hr = Write(current.Get());
            if (FAILED(hr)) return hr;
        }
        if (source_.duration > 0 && !end) {
            progress_.percent = static_cast<int>(std::clamp<int64_t>((time - first) * 100 / source_.duration, 0, 99));
        }
        if (end) break;
        current = std::move(frame);
    }
    if (!writer_) return MF_E_INVALIDSTREAMNUMBER;
    hr = writer_->Finalize();
    Log(L"Converted %lld frames", static_cast<long long>(written_));
    return hr;
}

uint64_t Mix(uint64_t hash, const void* data, size_t bytes) {
    const auto* p = static_cast<const uint8_t*>(data);
    for (size_t i = 0; i < bytes; ++i) hash = (hash ^ p[i]) * 0x100000001b3ull;
    return hash;
}

std::wstring CopiesFolder() {
    const std::wstring folder = DataFolder() + L"\\clips";
    CreateDirectoryW(folder.c_str(), nullptr);
    return folder;
}

constexpr size_t kNameLength = 16;

// Names a video by its path, size and date, so a replaced file is noticed.
std::wstring NameOf(const std::wstring& source) {
    uint64_t hash = 0xcbf29ce484222325ull;
    hash = Mix(hash, source.data(), source.size() * sizeof(wchar_t));
    hash = Mix(hash, &kRecipe, sizeof(kRecipe));
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (GetFileAttributesExW(source.c_str(), GetFileExInfoStandard, &data)) {
        hash = Mix(hash, &data.nFileSizeLow, sizeof(data.nFileSizeLow));
        hash = Mix(hash, &data.nFileSizeHigh, sizeof(data.nFileSizeHigh));
        hash = Mix(hash, &data.ftLastWriteTime, sizeof(data.ftLastWriteTime));
    }
    wchar_t name[32];
    _snwprintf_s(name, _TRUNCATE, L"%016llx", static_cast<unsigned long long>(hash));
    return name;
}

}  // namespace

std::wstring importer::CopyPath(const std::wstring& source, UINT width, UINT height, UINT fps,
                                Layout layout) {
    constexpr const wchar_t* kLayouts[] = {L"", L"_fit", L"_stretch", L"_crop"};
    wchar_t name[96];
    _snwprintf_s(name, _TRUNCATE, L"\\%s_%ux%u_%u%s.mp4", NameOf(source).c_str(), width, height, fps,
                 kLayouts[static_cast<UINT>(layout)]);
    return CopiesFolder() + name;
}

void importer::DeleteOtherCopies(const std::vector<std::wstring>& inUse) {
    const std::wstring folder = CopiesFolder();
    // Go by the names of the copies: a video itself can be on a drive that is not
    // connected now.
    const auto isInUse = [&](const wchar_t* name) {
        for (const std::wstring& copy : inUse) {
            if (_wcsnicmp(copy.c_str() + copy.find_last_of(L'\\') + 1, name, kNameLength) == 0) return true;
        }
        return false;
    };

    WIN32_FIND_DATAW found{};
    HANDLE search = FindFirstFileW((folder + L"\\*.mp4*").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (!isInUse(found.cFileName)) DeleteFileW((folder + L"\\" + found.cFileName).c_str());
    } while (FindNextFileW(search, &found));
    FindClose(search);
}

importer::Result importer::Convert(const Request& request, Progress& progress, std::wstring* reason) {
    progress.percent = 0;
    HRESULT hr;
    std::wstring part;
    {
        Job job(request, progress);
        part = job.PartPath();
        hr = job.Run();
    }
    if (SUCCEEDED(hr) && !MoveFileExW(part.c_str(), request.target.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        hr = HRESULT_FROM_WIN32(GetLastError());
    }
    if (SUCCEEDED(hr)) {
        progress.percent = 100;
        return Result::Done;
    }
    DeleteFileW(part.c_str());
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return Result::Cancelled;
    Failed(hr, L"Converting the video");
    *reason = Explain(hr);
    return Result::Failed;
}
