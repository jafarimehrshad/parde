#pragma once

#include "common.h"
#include "decoder.h"

#include <d3d11.h>
#include <dcomp.h>
#include <dxgi1_4.h>

#include <deque>

// Shows decoded pictures in the wallpaper window.
//
// Nothing is drawn. With GPU decoding, Windows' desktop compositor is handed the
// decoder's own textures, so a picture is never copied. Windows allows that only
// on the GPU that the main screen is wired to. On another one, and with CPU
// decoding, each picture is copied once.
class Presenter {
public:
    Presenter() = default;
    ~Presenter() { Close(); }
    Presenter(const Presenter&) = delete;
    Presenter& operator=(const Presenter&) = delete;

    // `screen` is the Screen::id of the one the window is on.
    bool Open(HWND window, const std::wstring& screen);
    void Close();

    ID3D11Device* Device() const { return device_.Get(); }

    // Shows one picture. Returns one that is no longer on the screen, if any.
    HRESULT Show(ComPtr<IMFSample> picture, const FrameFormat& format, ComPtr<IMFSample>* retired);

    // Gives cached graphics memory back while nothing is playing.
    void Trim();

private:
    HRESULT NewSurface(HANDLE* surface);
    HRESULT OpenDecodeChain(ID3D11Texture2D* texture, const FrameFormat& format);
    HRESULT ShowTexture(UINT slice, const FrameFormat& format);
    HRESULT ShowCopy(ID3D11Texture2D* texture, UINT slice, const FrameFormat& format);
    HRESULT ShowMemory(IMFSample* picture, const FrameFormat& format);
    HRESULT FitDecoderTextures(const FrameFormat& format);
    HRESULT OpenCopyChain(const FrameFormat& format);
    HRESULT FitCopies(const FrameFormat& format);
    bool WindowResized();

    HWND window_ = nullptr;
    UINT width_ = 0;
    UINT height_ = 0;

    ComPtr<ID3D11Device> device_;
    ComPtr<ID3D11DeviceContext> context_;
    ComPtr<IDXGIFactoryMedia> factory_;
    ComPtr<IDCompositionDevice> composition_;
    ComPtr<IDCompositionTarget> target_;
    ComPtr<IDCompositionVisual> visual_;
    HANDLE surface_ = nullptr;

    // Without copying: a swap chain made of the decoder's textures.
    ComPtr<IDXGIDecodeSwapChain> decodeChain_;
    ComPtr<ID3D11Texture2D> decoderTextures_;
    bool mustCopy_ = false;  // Windows refused to make one

    // With copying: a swap chain the pictures are written into.
    ComPtr<IDXGISwapChain1> copyChain_;
    UINT copyWidth_ = 0;
    UINT copyHeight_ = 0;
    ComPtr<ID3D11Texture2D> upload_;  // on the way from normal memory

    // The compositor may still be reading the last few pictures, so the decoder
    // must not get them back yet.
    std::deque<ComPtr<IMFSample>> onScreen_;
};
