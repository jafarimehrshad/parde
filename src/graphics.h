#pragma once

#include "common.h"

#include <d3d11.h>
#include <mfobjects.h>
#include <mfidl.h>

namespace graphics {

// Opens the GPU that a screen is really wired to, able to decode video. Screens
// are given by their Screen::id.
//
// On a laptop with two GPUs the usual way of asking is unreliable: the answer
// can depend on the name of the program. This asks the display configuration,
// so the other GPU is never opened and stays asleep.
bool OpenDisplayGpu(const std::wstring& screen, ComPtr<ID3D11Device>* device,
                    ComPtr<ID3D11DeviceContext>* context);

// The part of a picture to show so that it fills an area without being
// stretched. What does not fit is cropped equally on both sides.
RECT CropToFill(UINT pictureWidth, UINT pictureHeight, UINT areaWidth, UINT areaHeight);

// The texture and slice behind a sample, or null when it is in normal memory.
ComPtr<ID3D11Texture2D> TextureOf(IMFSample* sample, UINT* slice);

}  // namespace graphics
