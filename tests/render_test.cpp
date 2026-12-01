#include "renderer.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace {

struct Color {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

void CompositePixels(
    const ch::Image& image,
    int x,
    int y,
    int scale,
    std::vector<std::uint8_t>& output,
    int outputWidth,
    int outputHeight) {
    auto background = [](int px, int py) -> Color {
        const bool checker = (((px / 9) + (py / 9)) & 1) != 0;
        return checker ? Color{ 36, 40, 47 } : Color{ 25, 28, 34 };
    };

    for (int sy = 0; sy < image.height; ++sy) {
        for (int sx = 0; sx < image.width; ++sx) {
            const std::uint32_t pixel = image.pixels[static_cast<std::size_t>(sy) * image.width + sx];
            const int alpha = static_cast<int>((pixel >> 24) & 0xFFu);
            const int red = static_cast<int>((pixel >> 16) & 0xFFu);
            const int green = static_cast<int>((pixel >> 8) & 0xFFu);
            const int blue = static_cast<int>(pixel & 0xFFu);

            for (int dy = 0; dy < scale; ++dy) {
                for (int dx = 0; dx < scale; ++dx) {
                    const int px = x + (sx + 2) * scale + dx;
                    const int py = y + (sy + 2) * scale + dy;
                    if (px < 0 || py < 0 || px >= outputWidth || py >= outputHeight) {
                        continue;
                    }
                    const Color bg = background(px, py);
                    const int outR = red + bg.r * (255 - alpha) / 255;
                    const int outG = green + bg.g * (255 - alpha) / 255;
                    const int outB = blue + bg.b * (255 - alpha) / 255;
                    const std::size_t offset =
                        (static_cast<std::size_t>(py) * outputWidth + px) * 3;
                    output[offset + 0] = static_cast<std::uint8_t>(std::clamp(outR, 0, 255));
                    output[offset + 1] = static_cast<std::uint8_t>(std::clamp(outG, 0, 255));
                    output[offset + 2] = static_cast<std::uint8_t>(std::clamp(outB, 0, 255));
                }
            }
        }
    }
}

void WritePpm(
    const std::string& path,
    const std::vector<std::uint8_t>& pixels,
    int width,
    int height) {
    std::ofstream stream(path, std::ios::binary);
    stream << "P6\n" << width << " " << height << "\n255\n";
    stream.write(
        reinterpret_cast<const char*>(pixels.data()),
        static_cast<std::streamsize>(pixels.size()));
}

void ValidateImage(const ch::Image& image, const ch::RenderParams& params) {
    assert(image.width == image.height);
    assert(image.width == ch::CanvasSizeFor(params));
    assert(!image.pixels.empty());
    bool hasPixels = false;
    int maxAlpha = 0;
    for (std::uint32_t pixel : image.pixels) {
        const int alpha = static_cast<int>((pixel >> 24) & 0xFFu);
        const int red = static_cast<int>((pixel >> 16) & 0xFFu);
        const int green = static_cast<int>((pixel >> 8) & 0xFFu);
        const int blue = static_cast<int>(pixel & 0xFFu);
        assert(red <= alpha + 1);
        assert(green <= alpha + 1);
        assert(blue <= alpha + 1);
        if (alpha > 0) {
            hasPixels = true;
        }
        maxAlpha = std::max(maxAlpha, alpha);
    }
    assert(hasPixels);

    const int expectedMax = static_cast<int>(
        std::lround(255.0 * static_cast<double>(params.opacity) / 100.0));
    assert(maxAlpha <= expectedMax + 1);
    if (params.opacity == 100) {
        assert(maxAlpha >= 250);
    }
}

} // namespace

int main() {
    const std::uint32_t green = 0x39FF14;

    for (int shapeIndex = 0; shapeIndex < static_cast<int>(ch::Shape::Count); ++shapeIndex) {
        for (int opacity : { 30, 60, 100 }) {
            for (int size : { 4, 10, 32, 80 }) {
                ch::RenderParams params;
                params.shape = static_cast<ch::Shape>(shapeIndex);
                params.size = size;
                params.thickness = 4;
                params.gap = 20;
                params.opacity = opacity;
                params.color = green;
                params.outline = true;
                params.outlineColor = 0x000000;
                const ch::Image image = ch::Render(params);
                ValidateImage(image, params);
            }
        }
    }

    ch::RenderParams edge;
    edge.shape = ch::Shape::Cross;
    edge.size = 80;
    edge.thickness = 12;
    edge.gap = 80;
    edge.opacity = 100;
    edge.color = green;
    ValidateImage(ch::Render(edge), edge);

    std::cout << "renderer assertions passed\n";

    constexpr int cellWidth = 200;
    constexpr int cellHeight = 170;
    constexpr int columns = 6;
    constexpr int rows = 3;
    constexpr int scale = 3;
    const int sheetWidth = columns * cellWidth;
    const int sheetHeight = rows * cellHeight;
    std::vector<std::uint8_t> sheet(
        static_cast<std::size_t>(sheetWidth) * sheetHeight * 3, 14);

    const int opacities[rows] = { 35, 65, 100 };
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            ch::RenderParams params;
            params.shape = static_cast<ch::Shape>(column);
            params.size = 26;
            params.thickness = 3;
            params.gap = 22;
            params.opacity = opacities[row];
            params.color = green;
            params.outline = true;
            params.outlineColor = 0x000000;
            const ch::Image image = ch::Render(params);
            const int imageWidthScaled = image.width * scale;
            const int imageHeightScaled = image.height * scale;
            const int x = column * cellWidth + (cellWidth - imageWidthScaled) / 2;
            const int y = row * cellHeight + (cellHeight - imageHeightScaled) / 2;
            CompositePixels(image, x, y, scale, sheet, sheetWidth, sheetHeight);
        }
    }

    WritePpm("tests/render_contact.ppm", sheet, sheetWidth, sheetHeight);
    std::cout << "wrote tests/render_contact.ppm\n";
    return 0;
}
