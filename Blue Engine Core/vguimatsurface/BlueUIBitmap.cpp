// Copyright (c) 2026 Error7E35 Studio
// See the repository LICENSE.txt for Blue Engine licensing terms.

// 通用块压缩解码；输出可直接上传 Blue UI 画布。
// Generic block-compression decoding; output uploads directly to the Blue UI canvas.
#include "BlueUIBitmapAPI.h"
#include <array>
#include <cstring>
namespace
{
uint16_t U16(const uint8_t *p)
{
    return uint16_t(p[0]) | (uint16_t(p[1]) << 8);
}
std::array<uint8_t, 4> RGB(uint16_t c)
{
    const auto r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    return {uint8_t((r << 3) | (r >> 2)), uint8_t((g << 2) | (g >> 4)), uint8_t((b << 3) | (b >> 2)), 255};
}
BlueUIResult __cdecl Decode(BlueUIBitmapFormat format, uint32_t width, uint32_t height, const uint8_t *bytes,
                            uint32_t count, uint8_t *output, uint32_t capacity, uint32_t *required)
{
    using R = BlueUIResult;
    if (!required || !bytes || !width || !height || width > 4096 || height > 4096 || uint32_t(format) > uint32_t(BlueUIBitmapFormat::BGRA8) ||
        (!output && capacity))
        return R::InvalidArgument;
    *required = width * height * 4;
    const auto blockBytes = format == BlueUIBitmapFormat::Block1 ? 8u : 16u;
    const uint64_t expected = (format == BlueUIBitmapFormat::RGBA8 || format == BlueUIBitmapFormat::BGRA8)
                                  ? uint64_t(*required)
                                  : uint64_t((width + 3) / 4) * ((height + 3) / 4) * blockBytes;
    if (expected != count)
        return R::InvalidArgument;
    if (!output && !capacity)
        return R::Ok;
    if (capacity < *required)
        return R::InvalidArgument;
    if (format == BlueUIBitmapFormat::RGBA8)
    {
        std::memcpy(output, bytes, count);
        return R::Ok;
    }
    if (format == BlueUIBitmapFormat::BGRA8)
    {
        // 浏览器输入为 BGRA；仅交换红蓝通道，保留绿色和透明度。
        // Browser frames are BGRA: swap red/blue while preserving green and alpha.
        for (uint32_t offset = 0; offset < *required; offset += 4)
        {
            const uint8_t blue = bytes[offset], green = bytes[offset + 1];
            const uint8_t red = bytes[offset + 2], alpha = bytes[offset + 3];
            output[offset] = red;
            output[offset + 1] = green;
            output[offset + 2] = blue;
            output[offset + 3] = alpha;
        }
        return R::Ok;
    }
    const auto columns = (width + 3) / 4, rows = (height + 3) / 4;
    for (uint32_t by = 0; by < rows; ++by)
        for (uint32_t bx = 0; bx < columns; ++bx)
        {
            const auto *block = bytes + (by * columns + bx) * blockBytes;
            const auto *color = block + (format == BlueUIBitmapFormat::Block1 ? 0 : 8);
            const auto endpoint0 = U16(color), endpoint1 = U16(color + 2);
            std::array<std::array<uint8_t, 4>, 4> colors{RGB(endpoint0), RGB(endpoint1)};
            if (endpoint0 > endpoint1 || format != BlueUIBitmapFormat::Block1)
            {
                for (unsigned n = 0; n < 3; ++n)
                {
                    colors[2][n] = uint8_t((2 * colors[0][n] + colors[1][n]) / 3);
                    colors[3][n] = uint8_t((colors[0][n] + 2 * colors[1][n]) / 3);
                }
                colors[2][3] = colors[3][3] = 255;
            }
            else
            {
                for (unsigned n = 0; n < 3; ++n)
                    colors[2][n] = uint8_t((unsigned(colors[0][n]) + colors[1][n]) / 2);
                colors[2][3] = 255;
                colors[3] = {0, 0, 0, 0};
            }
            uint32_t indices = 0;
            for (unsigned n = 0; n < 4; ++n)
                indices |= uint32_t(color[4 + n]) << (8 * n);
            std::array<uint8_t, 8> alphas{block[0], block[1]};
            uint64_t alphaIndices = 0;
            if (format == BlueUIBitmapFormat::Block3)
            {
                if (alphas[0] > alphas[1])
                    for (unsigned n = 1; n <= 6; ++n)
                        alphas[n + 1] = uint8_t(((7 - n) * alphas[0] + n * alphas[1]) / 7);
                else
                {
                    for (unsigned n = 1; n <= 4; ++n)
                        alphas[n + 1] = uint8_t(((5 - n) * alphas[0] + n * alphas[1]) / 5);
                    alphas[6] = 0;
                    alphas[7] = 255;
                }
                for (unsigned n = 0; n < 6; ++n)
                    alphaIndices |= uint64_t(block[n + 2]) << (8 * n);
            }
            for (unsigned p = 0; p < 16; ++p)
            {
                const auto x = bx * 4 + p % 4, y = by * 4 + p / 4;
                if (x >= width || y >= height)
                    continue;
                auto pixel = colors[(indices >> (2 * p)) & 3];
                if (format == BlueUIBitmapFormat::Block2)
                    pixel[3] = uint8_t(((block[p / 2] >> ((p % 2) * 4)) & 15) * 17);
                else if (format == BlueUIBitmapFormat::Block3)
                    pixel[3] = alphas[(alphaIndices >> (3 * p)) & 7];
                std::memcpy(output + (y * width + x) * 4, pixel.data(), 4);
            }
        }
    return R::Ok;
}
const BlueUIBitmapAPI api{1, sizeof(api), Decode};
} // namespace
extern "C" __declspec(dllexport)
const BlueUIBitmapAPI *__cdecl BlueSurface_GetBitmapAPI(uint32_t version, uint32_t size)
{
    return version == 1 && size == sizeof(api) ? &api : nullptr;
}
