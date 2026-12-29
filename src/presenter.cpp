#include "presenter.h"

#include "graphics.h"

#include <algorithm>
#include <cstring>

namespace {

constexpr DWORD kAllAccess = 0x0003;  // COMPOSITIONOBJECT_ALL_ACCESS
constexpr size_t kPicturesInUse = 3;
constexpr UINT kVideo = DXGI_SWAP_CHAIN_FLAG_YUV_VIDEO | DXGI_SWAP_CHAIN_FLAG_FULLSCREEN_VIDEO;

}  // namespace

void Presenter::Close() {
    if (target_) {
        target_->SetRoot(nullptr);
        composition_->Commit();
    }
    onScreen_.clear();
    decodeChain_.Reset();
    decoderTextures_.Reset();
    copyChain_.Reset();
    upload_.Reset();
    visual_.Reset();
    target_.Reset();
    composition_.Reset();
    factory_.Reset();
    if (context_) {
        context_->ClearState();
        context_->Flush();
    }
    context_.Reset();
    device_.Reset();
    if (surface_) CloseHandle(surface_);
    surface_ = nullptr;
    width_ = height_ = copyWidth_ = copyHeight_ = 0;
    mustCopy_ = false;
}

bool Presenter::Open(HWND window, const std::wstring& screen) {
    Close();
    window_ = window;
    if (!graphics::OpenDisplayGpu(screen, &device_, &context_)) return false;

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> adapter;
    if (Failed(device_.As(&dxgi), L"Reading the GPU") || Failed(dxgi->GetAdapter(&adapter), L"Reading the GPU") ||
        Failed(adapter->GetParent(IID_PPV_ARGS(&factory_)), L"Finding the video display interface")) {
        return false;
    }
    if (Failed(DCompositionCreateDevice(dxgi.Get(), __uuidof(IDCompositionDevice),
                                        reinterpret_cast<void**>(composition_.ReleaseAndGetAddressOf())),
               L"Opening the compositor") ||
        Failed(composition_->CreateTargetForHwnd(window, FALSE, &target_), L"Attaching to the window") ||
        Failed(composition_->CreateVisual(&visual_), L"Creating the visual") ||
        Failed(target_->SetRoot(visual_.Get()), L"Showing the visual")) {
        return false;
    }
    WindowResized();
    return true;
}

bool Presenter::WindowResized() {
    RECT client{};
    GetClientRect(window_, &client);
    const UINT width = static_cast<UINT>(std::max<LONG>(client.right, 1));
    const UINT height = static_cast<UINT>(std::max<LONG>(client.bottom, 1));
    if (width == width_ && height == height_) return false;
    width_ = width;
    height_ = height;
    Log(L"The wallpaper is %ux%u", width, height);
    return true;
}

// Makes a new surface that a swap chain can fill, and puts it in the window.
HRESULT Presenter::NewSurface(HANDLE* surface) {
    if (surface_) CloseHandle(surface_);
    surface_ = nullptr;
    HRESULT hr = DCompositionCreateSurfaceHandle(kAllAccess, nullptr, &surface_);
    ComPtr<IUnknown> content;
    if (SUCCEEDED(hr)) hr = composition_->CreateSurfaceFromHandle(surface_, &content);
    if (SUCCEEDED(hr)) hr = visual_->SetContent(content.Get());
    *surface = surface_;
    return hr;
}

HRESULT Presenter::Show(ComPtr<IMFSample> picture, const FrameFormat& format, ComPtr<IMFSample>* retired) {
    UINT slice = 0;
    const ComPtr<ID3D11Texture2D> texture = graphics::TextureOf(picture.Get(), &slice);
    if (texture && !mustCopy_ && decoderTextures_ != texture) {
        const HRESULT hr = OpenDecodeChain(texture.Get(), format);
        if (hr == E_INVALIDARG || hr == DXGI_ERROR_INVALID_CALL) {
            Log(L"This GPU can't show the decoder's own pictures (0x%08X); copying them", static_cast<unsigned>(hr));
            mustCopy_ = true;
        } else if (FAILED(hr)) {
            return hr;
        }
    }
    if (!texture || mustCopy_) {
        const HRESULT hr = texture ? ShowCopy(texture.Get(), slice, format) : ShowMemory(picture.Get(), format);
        *retired = std::move(picture);  // it was copied, so it is free already
        return hr;
    }

    const HRESULT hr = ShowTexture(slice, format);
    if (FAILED(hr)) return hr;
    onScreen_.push_back(std::move(picture));
    if (onScreen_.size() > kPicturesInUse) {
        *retired = std::move(onScreen_.front());
        onScreen_.pop_front();
    }
    return S_OK;
}

HRESULT Presenter::FitDecoderTextures(const FrameFormat& format) {
    const RECT source = graphics::CropToFill(format.width, format.height, width_, height_);
    const RECT target{0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_)};
    UINT colours = format.fullRange ? 0 : DXGI_MULTIPLANE_OVERLAY_YCbCr_FLAG_NOMINAL_RANGE;
    if (!format.bt601) colours |= DXGI_MULTIPLANE_OVERLAY_YCbCr_FLAG_BT709;

    HRESULT hr = decodeChain_->SetColorSpace(static_cast<DXGI_MULTIPLANE_OVERLAY_YCbCr_FLAGS>(colours));
    if (SUCCEEDED(hr)) hr = decodeChain_->SetSourceRect(&source);
    if (SUCCEEDED(hr)) hr = decodeChain_->SetTargetRect(&target);
    if (SUCCEEDED(hr)) hr = decodeChain_->SetDestSize(width_, height_);
    return hr;
}

HRESULT Presenter::OpenDecodeChain(ID3D11Texture2D* texture, const FrameFormat& format) {
    ComPtr<IDXGIResource> resource;
    HANDLE surface = nullptr;
    HRESULT hr = texture->QueryInterface(IID_PPV_ARGS(&resource));
    if (SUCCEEDED(hr)) hr = NewSurface(&surface);
    DXGI_DECODE_SWAP_CHAIN_DESC desc{kVideo};
    if (SUCCEEDED(hr)) {
        hr = factory_->CreateDecodeSwapChainForCompositionSurfaceHandle(device_.Get(), surface, &desc, resource.Get(),
                                                                        nullptr, &decodeChain_);
    }
    if (SUCCEEDED(hr)) hr = FitDecoderTextures(format);
    if (SUCCEEDED(hr)) hr = composition_->Commit();
    if (SUCCEEDED(hr)) decoderTextures_ = texture;
    return hr;
}

HRESULT Presenter::ShowTexture(UINT slice, const FrameFormat& format) {
    if (WindowResized()) {
        const HRESULT hr = FitDecoderTextures(format);
        if (FAILED(hr)) return hr;
    }
    return decodeChain_->PresentBuffer(slice, 1, 0);
}

// The compositor scales the copied picture; the window cuts off the rest.
HRESULT Presenter::FitCopies(const FrameFormat& format) {
    const RECT source = graphics::CropToFill(format.width, format.height, width_, height_);
    const float scaleX = float(width_) / float(source.right - source.left);
    const float scaleY = float(height_) / float(source.bottom - source.top);
    D2D_MATRIX_3X2_F matrix{};
    matrix._11 = scaleX;
    matrix._22 = scaleY;
    matrix._31 = -float(source.left) * scaleX;
    matrix._32 = -float(source.top) * scaleY;
    HRESULT hr = visual_->SetTransform(matrix);
    if (SUCCEEDED(hr)) hr = composition_->Commit();
    return hr;
}

// Makes the swap chain that pictures are copied into, unless there is one that fits.
HRESULT Presenter::OpenCopyChain(const FrameFormat& format) {
    const bool resized = WindowResized();
    if (copyChain_ && copyWidth_ == format.width && copyHeight_ == format.height) {
        return resized ? FitCopies(format) : S_OK;
    }
    HANDLE surface = nullptr;
    HRESULT hr = NewSurface(&surface);
    DXGI_SWAP_CHAIN_DESC1 desc{};
    desc.Width = (format.width + 1) & ~1u;
    desc.Height = (format.height + 1) & ~1u;
    desc.Format = DXGI_FORMAT_NV12;
    desc.SampleDesc.Count = 1;
    desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    desc.BufferCount = 2;
    desc.Scaling = DXGI_SCALING_STRETCH;
    desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
    desc.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    desc.Flags = kVideo;
    if (SUCCEEDED(hr)) {
        hr = factory_->CreateSwapChainForCompositionSurfaceHandle(device_.Get(), surface, &desc, nullptr,
                                                                  copyChain_.ReleaseAndGetAddressOf());
    }
    ComPtr<IDXGISwapChain3> colour;
    if (SUCCEEDED(hr) && SUCCEEDED(copyChain_.As(&colour))) {
        colour->SetColorSpace1(format.bt601 ? DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P601
                                            : DXGI_COLOR_SPACE_YCBCR_STUDIO_G22_LEFT_P709);
    }
    if (SUCCEEDED(hr)) hr = FitCopies(format);
    if (FAILED(hr)) return hr;
    copyWidth_ = format.width;
    copyHeight_ = format.height;
    upload_.Reset();
    return S_OK;
}

// Copies a decoded picture within the GPU's memory.
HRESULT Presenter::ShowCopy(ID3D11Texture2D* texture, UINT slice, const FrameFormat& format) {
    HRESULT hr = OpenCopyChain(format);
    ComPtr<ID3D11Texture2D> back;
    if (SUCCEEDED(hr)) hr = copyChain_->GetBuffer(0, IID_PPV_ARGS(&back));
    if (FAILED(hr)) return hr;
    // The decoder's textures can be larger than the picture.
    const D3D11_BOX picture{0, 0, 0, (format.width + 1) & ~1u, (format.height + 1) & ~1u, 1};
    context_->CopySubresourceRegion(back.Get(), 0, 0, 0, 0, texture, slice, &picture);
    return copyChain_->Present(1, 0);
}

HRESULT Presenter::ShowMemory(IMFSample* picture, const FrameFormat& format) {
    HRESULT hr = OpenCopyChain(format);
    if (SUCCEEDED(hr) && !upload_) {
        D3D11_TEXTURE2D_DESC staging{};
        staging.Width = (format.width + 1) & ~1u;
        staging.Height = (format.height + 1) & ~1u;
        staging.MipLevels = staging.ArraySize = staging.SampleDesc.Count = 1;
        staging.Format = DXGI_FORMAT_NV12;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        hr = device_->CreateTexture2D(&staging, nullptr, &upload_);
    }
    if (FAILED(hr)) return hr;

    ComPtr<IMFMediaBuffer> buffer;
    BYTE* pixels = nullptr;
    hr = picture->ConvertToContiguousBuffer(&buffer);
    if (SUCCEEDED(hr)) hr = buffer->Lock(&pixels, nullptr, nullptr);
    if (FAILED(hr)) return hr;
    D3D11_MAPPED_SUBRESOURCE mapped{};
    hr = context_->Map(upload_.Get(), 0, D3D11_MAP_WRITE, 0, &mapped);
    if (SUCCEEDED(hr)) {
        const UINT width = (format.width + 1) & ~1u;
        const UINT height = (format.height + 1) & ~1u;
        auto* target = static_cast<BYTE*>(mapped.pData);
        for (UINT y = 0; y < height; ++y) {
            std::memcpy(target + size_t(y) * mapped.RowPitch, pixels + size_t(y) * format.stride, width);
        }
        const BYTE* colour = pixels + size_t(format.codedHeight) * format.stride;
        target += size_t(height) * mapped.RowPitch;
        for (UINT y = 0; y < height / 2; ++y) {
            std::memcpy(target + size_t(y) * mapped.RowPitch, colour + size_t(y) * format.stride, width);
        }
        context_->Unmap(upload_.Get(), 0);
    }
    buffer->Unlock();
    if (FAILED(hr)) return hr;

    ComPtr<ID3D11Texture2D> back;
    hr = copyChain_->GetBuffer(0, IID_PPV_ARGS(&back));
    if (FAILED(hr)) return hr;
    context_->CopyResource(back.Get(), upload_.Get());
    return copyChain_->Present(1, 0);
}

void Presenter::Trim() {
    ComPtr<IDXGIDevice3> dxgi;
    if (device_ && SUCCEEDED(device_.As(&dxgi))) dxgi->Trim();
}
