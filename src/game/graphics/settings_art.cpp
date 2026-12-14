#include "settings_art.h"

namespace nabbit {

void Canvas::icon(Icon kind, float x, float y, ImU32 col) const
{
    const float pen = std::max(scale * 2.2f, 1.2f);
    switch (kind) {
    case Devices: {
        ImVec2 pad[] = {
            point(x - 13, y + 5), point(x - 10, y - 6), point(x - 7, y - 8),  point(x + 7, y - 8),
            point(x + 10, y - 6), point(x + 13, y + 5), point(x + 12, y + 8), point(x + 9, y + 8),
            point(x + 5, y + 4),  point(x - 5, y + 4),  point(x - 9, y + 8),  point(x - 12, y + 8),
        };
        draw->AddPolyline(pad, IM_ARRAYSIZE(pad), col, pen, ImDrawFlags_Closed);
        stroke(x - 8, y - 2, x - 3, y - 2, col);
        stroke(x - 5.5f, y - 4.5f, x - 5.5f, y + .5f, col);
        dot(x + 4, y - .5f, 1.5f, col);
        dot(x + 7, y - 3.5f, 1.5f, col);
        break;
    }
    case Keyboard:
        outline(x - 13, y - 9, 26, 18, 4, col, 2);
        for (int i = -2; i <= 2; ++i)
            for (int j = -1; j <= 0; ++j)
                dot(x + i * 4, y + j * 4, 1.1f, col);
        stroke(x - 5, y + 4, x + 5, y + 4, col);
        break;
    case Buttons:
        ring(x, y - 8, 3.4f, col);
        ring(x, y + 8, 3.4f, col);
        ring(x - 8, y, 3.4f, col);
        dot(x + 8, y, 4.4f, col);
        break;
    case Sound: {
        ImVec2 speaker[] = {point(x - 11, y - 4), point(x - 6, y - 4), point(x, y - 10),
                            point(x, y + 10),     point(x - 6, y + 4), point(x - 11, y + 4)};
        draw->AddPolyline(speaker, IM_ARRAYSIZE(speaker), col, pen, ImDrawFlags_Closed);
        for (int r : {6, 11}) {
            draw->PathArcTo(point(x, y), r * scale, -.81f, .81f);
            draw->PathStroke(col, pen);
        }
        break;
    }
    case Screen:
        outline(x - 12, y - 10, 24, 16, 3, col, 2.2f);
        stroke(x, y + 6, x, y + 10, col);
        stroke(x - 7, y + 10, x + 7, y + 10, col);
        break;
    case Window:
        outline(x - 11, y - 10, 22, 20, 4, col, 2.2f);
        stroke(x - 10, y - 4, x + 10, y - 4, col);
        dot(x - 6, y - 7, 1, col);
        break;
    case World:
        ring(x, y, 11, col);
        draw->AddEllipse(point(x, y), {5 * scale, 11 * scale}, col, 0, 0, pen * .82f);
        stroke(x - 11, y, x + 11, y, col);
        break;
    case Sliders:
        for (int i = -1; i <= 1; ++i) {
            float cx = x + (i ? -4 : 5), cy = y + 8 * i;
            stroke(x - 12, cy, x + 12, cy, col, 2.6f);
            dot(cx, cy, 3.5f, col);
        }
        break;
    case Close:
        stroke(x - 6, y - 6, x + 6, y + 6, col, 2.6f);
        stroke(x - 6, y + 6, x + 6, y - 6, col, 2.6f);
        break;
    case Info:
        ring(x, y, 8.5f, col, 1.8f);
        dot(x, y - 3.5f, 1.2f, col);
        stroke(x, y, x, y + 5, col);
        break;
    }
}

// Draw the header in panel coordinates so it stays sharp on high-density displays
void Canvas::sky(float width, float height) const
{
    gradient(0, 0, width, height, 24, color(0x332767), color(0x6745ac),
             ImDrawFlags_RoundCornersTop);
    const float x = width - 170, y = height * .44f;
    for (int r = 1; r <= 8; ++r)
        dot(x, y, 21 + 5 * r, color(0xffc27b, 7));
    dot(x, y, 21, color(0xffe49c));
    dot(x + 8, y - 5, 18, color(0x57408e));
    auto glint = [this](float px, float py, float r, ImU32 col) {
        const ImVec2 star[] = {point(px, py - r),        point(px + .23f * r, py - .23f * r),
                               point(px + .76f * r, py), point(px + .23f * r, py + .23f * r),
                               point(px, py + r),        point(px - .23f * r, py + .23f * r),
                               point(px - .76f * r, py), point(px - .23f * r, py - .23f * r)};
        draw->AddConcavePolyFilled(star, IM_ARRAYSIZE(star), col);
    };
    for (int i = 0; i < 47; ++i) {
        float px = 300 + (width - 388) * ((i * 137) % 71) / 71.f;
        float py = 6 + (height - 12) * ((i * 59) % 43) / 43.f;
        if (std::hypot(px - x, py - y) > 29)
            dot(px, py, 1 + .35f * (i % 3), color(0xffefff, 75 + 32 * (i % 5)));
    }
    float twinkle = std::sin((float)ImGui::GetTime() * 2);
    glint(x + 53, y - 11, 6 + twinkle, color(0xffebaa));
    glint(x - 56, y + 6, 7 - 2 * twinkle, white);
    glint(x + 9, y - 6, 5, gold);
    if (width > 700) {
        draw->AddTriangleFilled(point(x - 309, y + 9), point(x - 228, y - 20),
                                point(x - 308, y + 12), color(0xe2c1ff, 100));
        glint(x - 309, y + 11, 9, color(0xffefbd));
        glint(x - 401, y - 17, 5, color(0xe1ceff));
    }
    // Overlapping silhouettes keep the horizon continuous at both aspect ratios
    for (int layer = 0; layer < 2; ++layer) {
        ImU32 shade = layer ? color(0x30295a) : color(0x483683);
        for (int i = 0; i < 7; ++i) {
            float peak = width - 26 - i * 84 - layer * 38;
            if (peak < 334)
                break;
            float base = height - 1;
            float high = base - (16 + (i * 17 + 12) % 32) * (layer ? .6f : 1.f) * height / 94;
            float right = std::min(peak + 110, width);
            draw->AddTriangleFilled(point(peak - 110, base), point(peak, high), point(right, base),
                                    shade);
            if (right == width)
                draw->AddTriangleFilled(point(peak, high), point(width, high + 6),
                                        point(width, base), shade);
        }
    }
    stroke(0, height - 1, width, height - 1, color(0x9678d6, 128), 1.5f);
}

} // namespace nabbit
