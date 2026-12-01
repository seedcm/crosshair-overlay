#pragma once

#include <cstdint>
#include <vector>

namespace ch {

enum class Shape : int {
    Cross = 0,
    Dot,
    Ring,
    TShape,
    CrossDot,
    XShape,
    Count
};

struct RenderParams {
    Shape shape = Shape::Cross;
    int size = 10;            // Arm length / outer radius, in physical pixels.
    int thickness = 2;        // Stroke width in pixels.
    int gap = 20;             // Center gap as a percentage of size (0-80).
    int opacity = 90;         // Overall opacity percentage (10-100).
    std::uint32_t color = 0x39FF14;        // 0xRRGGBB.
    bool outline = true;
    std::uint32_t outlineColor = 0x000000; // 0xRRGGBB.
};

struct Image {
    int width = 0;
    int height = 0;

    // Premultiplied BGRA, laid out exactly like a top-down 32bpp Win32 DIB.
    std::vector<std::uint32_t> pixels;
};

// Smallest even square canvas that can hold the crosshair with a safety margin.
int CanvasSizeFor(const RenderParams& params);

// Render on a canvas sized by CanvasSizeFor().
Image Render(const RenderParams& params);

// Render on a caller supplied square canvas. Used by the settings preview.
Image RenderWithCanvas(const RenderParams& params, int canvasSize);

const wchar_t* ShapeName(Shape shape);
const char* ShapeKey(Shape shape);
Shape ShapeFromKey(const char* key);

} // namespace ch
