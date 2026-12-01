#pragma once

#include <Windows.h>
#include <cstdint>

namespace NativeCode { class Code; }

namespace LayerPaletteRefresh
{
void Install(uint8_t* image, uint32_t imageSize, const NativeCode::Code& code, uint32_t rowDraw);
bool Request(HWND host);
}
