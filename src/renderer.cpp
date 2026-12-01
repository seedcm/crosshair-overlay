#include "renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace ch {
namespace {

constexpr float kSqrt2 = 1.41421356237f;
constexpr float kLarge = 1.0e9f;

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

Vec2 operator-(Vec2 a, Vec2 b) { return { a.x - b.x, a.y - b.y }; }
Vec2 operator*(Vec2 v, float scale) { return { v.x * scale, v.y * scale }; }

Vec2 Abs(Vec2 v) { return { std::fabs(v.x), std::fabs(v.y) }; }
float Dot(Vec2 a, Vec2 b) { return a.x * b.x + a.y * b.y; }
float Length(Vec2 v) { return std::sqrt(Dot(v, v)); }
float MaxComponent(Vec2 v) { return std::max(v.x, v.y); }

float Clamp01(float v) {
    return std::max(0.0f, std::min(1.0f, v));
}

float SdBox(Vec2 point, Vec2 halfSize) {
    const Vec2 q = Abs(point) - halfSize;
    return Length({ std::max(q.x, 0.0f), std::max(q.y, 0.0f) }) +
           std::min(MaxComponent(q), 0.0f);
}

float SdSegment(Vec2 point, Vec2 a, Vec2 b) {
    const Vec2 pa = point - a;
    const Vec2 ba = b - a;
    const float denominator = Dot(ba, ba);
    const float h = denominator > 0.0f ? Clamp01(Dot(pa, ba) / denominator) : 0.0f;
    return Length(pa - ba * h);
}

float SdCapsule(Vec2 point, Vec2 a, Vec2 b, float radius) {
    return SdSegment(point, a, b) - radius;
}

float Union(float a, float b) {
    return std::min(a, b);
}

float CrossArmsDistance(
    Vec2 point,
    float size,
    float halfThickness,
    float gapPx) {
    const float armLength = std::max(0.0f, size - gapPx);
    if (armLength <= 0.0f) {
        return kLarge;
    }
    const float armCenter = gapPx + armLength * 0.5f;
    const Vec2 verticalHalf = { halfThickness, armLength * 0.5f };
    const Vec2 horizontalHalf = { armLength * 0.5f, halfThickness };
    float distance = SdBox({ point.x, point.y + armCenter }, verticalHalf);
    distance = Union(distance, SdBox({ point.x, point.y - armCenter }, verticalHalf));
    distance = Union(distance, SdBox({ point.x + armCenter, point.y }, horizontalHalf));
    distance = Union(distance, SdBox({ point.x - armCenter, point.y }, horizontalHalf));
    return distance;
}

RenderParams Sanitize(const RenderParams& input) {
    RenderParams p = input;
    if (static_cast<int>(p.shape) < 0 ||
        static_cast<int>(p.shape) >= static_cast<int>(Shape::Count)) {
        p.shape = Shape::Cross;
    }
    p.size = std::max(2, std::min(p.size, 512));
    p.thickness = std::max(1, std::min(p.thickness, 64));
    p.gap = std::max(0, std::min(p.gap, 80));
    p.opacity = std::max(0, std::min(p.opacity, 100));
    p.color &= 0x00FFFFFFu;
    p.outlineColor &= 0x00FFFFFFu;
    return p;
}

float OutlineWidth(const RenderParams& p) {
    if (!p.outline) {
        return 0.0f;
    }
    if (p.shape == Shape::Dot) {
        // Thickness is not adjustable for a dot, so do not let its hidden
        // value influence the outline.
        return 1.5f;
    }
    return std::max(1.0f, std::min(3.0f, static_cast<float>(p.thickness) * 0.35f));
}

float ShapeDistance(Vec2 point, const RenderParams& p) {
    const float size = static_cast<float>(p.size);
    const float thickness = static_cast<float>(p.thickness);
    const float halfThickness = thickness * 0.5f;
    const float gapPx = size * (static_cast<float>(p.gap) / 100.0f);

    switch (p.shape) {
    case Shape::Dot:
        return Length(point) - size;

    case Shape::Ring: {
        const float stroke = std::min(thickness, size * 0.9f);
        const float centerRadius = std::max(0.5f, size - stroke * 0.5f);
        return std::fabs(Length(point) - centerRadius) - stroke * 0.5f;
    }

    case Shape::TShape: {
        const float topBar = SdBox(point, { size, halfThickness });
        const float stemCenterY = size * 0.5f;
        const float stem = SdBox(
            { point.x, point.y - stemCenterY },
            { halfThickness, size * 0.5f });
        return Union(topBar, stem);
    }

    case Shape::CrossDot: {
        const float arms = CrossArmsDistance(point, size, halfThickness, gapPx);
        const float dotRadius = std::max(2.0f, std::min(5.0f, thickness * 0.9f));
        return Union(arms, Length(point) - dotRadius);
    }

    case Shape::XShape: {
        const float start = gapPx / kSqrt2;
        float distance = kLarge;
        const Vec2 starts[4] = {
            { start, start }, { -start, start }, { start, -start }, { -start, -start }
        };
        const Vec2 ends[4] = {
            { size, size }, { -size, size }, { size, -size }, { -size, -size }
        };
        for (int i = 0; i < 4; ++i) {
            distance = Union(distance, SdCapsule(point, starts[i], ends[i], halfThickness));
        }
        return distance;
    }

    case Shape::Cross:
    default:
        return CrossArmsDistance(point, size, halfThickness, gapPx);
    }
}

float Coverage(float signedDistance) {
    return std::max(0.0f, std::min(1.0f, 0.5f - signedDistance));
}

void SourceOver(
    float coverage,
    std::uint32_t color,
    float& outAlpha,
    float& outRed,
    float& outGreen,
    float& outBlue) {
    const float sourceAlpha = coverage;
    if (sourceAlpha <= 0.0f) {
        return;
    }
    const float red = static_cast<float>((color >> 16) & 0xFFu) / 255.0f;
    const float green = static_cast<float>((color >> 8) & 0xFFu) / 255.0f;
    const float blue = static_cast<float>(color & 0xFFu) / 255.0f;
    const float inverse = 1.0f - sourceAlpha;

    outRed = red * sourceAlpha + outRed * inverse;
    outGreen = green * sourceAlpha + outGreen * inverse;
    outBlue = blue * sourceAlpha + outBlue * inverse;
    outAlpha = sourceAlpha + outAlpha * inverse;
}

std::uint32_t ToPixel(float alpha, float red, float green, float blue) {
    const auto convert = [](float value) -> std::uint32_t {
        return static_cast<std::uint32_t>(
            std::lround(std::max(0.0f, std::min(1.0f, value)) * 255.0f));
    };
    return (convert(alpha) << 24) | (convert(red) << 16) |
           (convert(green) << 8) | convert(blue);
}

} // namespace

int CanvasSizeFor(const RenderParams& input) {
    RenderParams p = Sanitize(input);
    const float outline = OutlineWidth(p);
    float halfExtent = static_cast<float>(p.size) + outline + 3.0f;

    if (p.shape == Shape::XShape) {
        halfExtent += static_cast<float>(p.thickness) * 0.5f;
    }

    int diameter = static_cast<int>(std::ceil(halfExtent * 2.0f));
    diameter = std::max(8, diameter);
    if ((diameter & 1) != 0) {
        ++diameter;
    }
    return diameter;
}

Image RenderWithCanvas(const RenderParams& input, int canvasSize) {
    const RenderParams p = Sanitize(input);
    Image image;
    image.width = std::max(8, canvasSize);
    image.height = image.width;
    image.pixels.assign(
        static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height),
        0u);

    const float center = static_cast<float>(image.width) * 0.5f;
    const float opacity = static_cast<float>(p.opacity) / 100.0f;
    const float outlineWidth = OutlineWidth(p);

    for (int y = 0; y < image.height; ++y) {
        for (int x = 0; x < image.width; ++x) {
            const Vec2 point = {
                static_cast<float>(x) + 0.5f - center,
                static_cast<float>(y) + 0.5f - center
            };
            const float distance = ShapeDistance(point, p);
            const float fillCoverage = Coverage(distance);
            const float outlineCoverage = p.outline ? Coverage(distance - outlineWidth) : 0.0f;

            if (fillCoverage <= 0.0f && outlineCoverage <= 0.0f) {
                continue;
            }

            float alpha = 0.0f;
            float red = 0.0f;
            float green = 0.0f;
            float blue = 0.0f;

            if (p.outline) {
                SourceOver(outlineCoverage, p.outlineColor, alpha, red, green, blue);
            }
            SourceOver(fillCoverage, p.color, alpha, red, green, blue);

            image.pixels[static_cast<std::size_t>(y) * image.width + x] =
                ToPixel(alpha * opacity, red * opacity, green * opacity, blue * opacity);
        }
    }

    return image;
}

Image Render(const RenderParams& params) {
    return RenderWithCanvas(params, CanvasSizeFor(params));
}

const wchar_t* ShapeName(Shape shape) {
    switch (shape) {
    case Shape::Dot: return L"圆点";
    case Shape::Ring: return L"圆环";
    case Shape::TShape: return L"T 形";
    case Shape::CrossDot: return L"十字 + 圆点";
    case Shape::XShape: return L"斜十字";
    case Shape::Cross:
    default: return L"十字";
    }
}

const char* ShapeKey(Shape shape) {
    switch (shape) {
    case Shape::Dot: return "dot";
    case Shape::Ring: return "ring";
    case Shape::TShape: return "t";
    case Shape::CrossDot: return "crossdot";
    case Shape::XShape: return "x";
    case Shape::Cross:
    default: return "cross";
    }
}

Shape ShapeFromKey(const char* key) {
    if (key == nullptr) {
        return Shape::Cross;
    }
    if (std::strcmp(key, "dot") == 0) return Shape::Dot;
    if (std::strcmp(key, "ring") == 0) return Shape::Ring;
    if (std::strcmp(key, "t") == 0) return Shape::TShape;
    if (std::strcmp(key, "crossdot") == 0) return Shape::CrossDot;
    if (std::strcmp(key, "x") == 0) return Shape::XShape;
    return Shape::Cross;
}

} // namespace ch
