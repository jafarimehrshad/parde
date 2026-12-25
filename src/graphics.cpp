#include "graphics.h"

#include <d3d10.h>
#include <dxgi1_2.h>
#include <mfapi.h>

#include <vector>

namespace {

bool SameLuid(const LUID& a, const LUID& b) { return a.LowPart == b.LowPart && a.HighPart == b.HighPart; }

// The adapter that drives the primary screen, from the display configuration.
bool FindDisplayAdapter(LUID* found) {
    UINT32 pathCount = 0, modeCount = 0;
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &pathCount, &modeCount) != ERROR_SUCCESS) return false;
    std::vector<DISPLAYCONFIG_PATH_INFO> paths(pathCount);
    std::vector<DISPLAYCONFIG_MODE_INFO> modes(modeCount);
    if (QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &pathCount, paths.data(), &modeCount, modes.data(), nullptr) !=
        ERROR_SUCCESS) {
        return false;
    }
    for (UINT32 i = 0; i < pathCount; ++i) {
        const UINT32 index = paths[i].sourceInfo.modeInfoIdx;
        if (index >= modeCount || modes[index].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) continue;
        // The primary screen is the one at the origin of the desktop.
        const POINTL position = modes[index].sourceMode.position;
        if (position.x != 0 || position.y != 0) continue;
        *found = paths[i].sourceInfo.adapterId;
        return true;
    }
    return false;
}

ComPtr<IDXGIAdapter> DisplayAdapter() {
    LUID wanted{};
    ComPtr<IDXGIFactory1> factory;
    if (!FindDisplayAdapter(&wanted) || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) return nullptr;
    ComPtr<IDXGIAdapter> adapter;
    for (UINT i = 0; factory->EnumAdapters(i, &adapter) == S_OK; ++i, adapter.Reset()) {
        DXGI_ADAPTER_DESC about{};
        if (SUCCEEDED(adapter->GetDesc(&about)) && SameLuid(about.AdapterLuid, wanted)) return adapter;
    }
    return nullptr;
}

}  // namespace

bool graphics::OpenDisplayGpu(ComPtr<ID3D11Device>* device, ComPtr<ID3D11DeviceContext>* context) {
    const ComPtr<IDXGIAdapter> adapter = DisplayAdapter();
    const D3D_DRIVER_TYPE type = adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_VIDEO_SUPPORT |
                       D3D11_CREATE_DEVICE_PREVENT_INTERNAL_THREADING_OPTIMIZATIONS;
    if (Failed(D3D11CreateDevice(adapter.Get(), type, nullptr, flags, nullptr, 0, D3D11_SDK_VERSION,
                                 device->ReleaseAndGetAddressOf(), nullptr, context->ReleaseAndGetAddressOf()),
               L"Opening the GPU")) {
        return false;
    }

    // Media Foundation uses the device from its own threads.
    ComPtr<ID3D10Multithread> threads;
    if (SUCCEEDED(device->As(&threads))) threads->SetMultithreadProtected(TRUE);

    ComPtr<IDXGIDevice> dxgi;
    ComPtr<IDXGIAdapter> used;
    DXGI_ADAPTER_DESC about{};
    if (SUCCEEDED(device->As(&dxgi)) && SUCCEEDED(dxgi->GetAdapter(&used)) && SUCCEEDED(used->GetDesc(&about))) {
        Log(L"Using %s", about.Description);
    }
    return true;
}

RECT graphics::CropToFill(UINT pictureWidth, UINT pictureHeight, UINT areaWidth, UINT areaHeight) {
    uint64_t width = pictureWidth;
    uint64_t height = pictureHeight;
    if (uint64_t(pictureWidth) * areaHeight > uint64_t(areaWidth) * pictureHeight) {
        width = uint64_t(pictureHeight) * areaWidth / areaHeight;
    } else {
        height = uint64_t(pictureWidth) * areaHeight / areaWidth;
    }
    // Colour is stored for pairs of pixels, so stay on even numbers.
    const LONG left = static_cast<LONG>((pictureWidth - width) / 2) & ~1;
    const LONG top = static_cast<LONG>((pictureHeight - height) / 2) & ~1;
    return {left, top, left + static_cast<LONG>(width), top + static_cast<LONG>(height)};
}

ComPtr<ID3D11Texture2D> graphics::TextureOf(IMFSample* sample, UINT* slice) {
    ComPtr<IMFMediaBuffer> buffer;
    ComPtr<IMFDXGIBuffer> onGpu;
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(sample->GetBufferByIndex(0, &buffer)) || FAILED(buffer.As(&onGpu)) ||
        FAILED(onGpu->GetResource(IID_PPV_ARGS(&texture))) || FAILED(onGpu->GetSubresourceIndex(slice))) {
        return nullptr;
    }
    return texture;
}
