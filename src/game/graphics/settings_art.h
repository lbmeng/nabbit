#pragma once

#include "imgui.h"

#include <algorithm>
#include <cmath>

namespace nabbit {

constexpr ImU32 color(unsigned rgb, unsigned alpha = 255)
{
    return IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, alpha);
}

constexpr ImU32 white = color(0xfcfaff), gold = color(0xffd357), muted = color(0xb8b9d7);
constexpr ImU32 ink = color(0x28203e), line = color(0x535174, 120);

enum Icon { Devices, Keyboard, Buttons, Sound, Screen, Window, World, Sliders, Close, Info };

struct Canvas {
    ImDrawList *draw;
    float left, top, scale;

    ImVec2 point(float x, float y) const
    {
        return {left + x * scale, top + y * scale};
    }

    Canvas local(float x, float y, float zoom = 1) const
    {
        ImVec2 origin = point(x, y);
        return {draw, origin.x, origin.y, scale * zoom};
    }

    void box(float x, float y, float w, float h, float radius, ImU32 fill) const
    {
        draw->AddRectFilled(point(x, y), point(x + w, y + h), fill, radius * scale);
    }

    void outline(float x, float y, float w, float h, float r, ImU32 col, float stroke = 1) const
    {
        draw->AddRect(point(x, y), point(x + w, y + h), col, r * scale,
                      std::max(1.f, stroke * scale));
    }

    void gradient(float x, float y, float w, float h, float r, ImU32 a, ImU32 b,
                  ImDrawFlags flags = 0) const
    {
        int first = draw->VtxBuffer.Size;
        draw->AddRectFilled(point(x, y), point(x + w, y + h), a, r * scale, flags);
        for (int i = first; i < draw->VtxBuffer.Size; ++i) {
            ImDrawVert &v = draw->VtxBuffer[i];
            float t = std::clamp(((v.pos.y - top) / scale - y) / h, 0.f, 1.f);
            ImU32 rgb = 0;
            for (int shift : {0, 8, 16})
                rgb |= (ImU32)(((a >> shift) & 255) * (1 - t) + ((b >> shift) & 255) * t) << shift;
            v.col = (v.col & IM_COL32_A_MASK) | rgb;
        }
    }

    void stroke(float x, float y, float x2, float y2, ImU32 col, float width = 2) const
    {
        draw->AddLine(point(x, y), point(x2, y2), col, std::max(1.f, width * scale));
    }

    void dot(float x, float y, float r, ImU32 col) const
    {
        draw->AddCircleFilled(point(x, y), r * scale, col);
    }

    void ring(float x, float y, float r, ImU32 col, float width = 2) const
    {
        draw->AddCircle(point(x, y), r * scale, col, 0, std::max(1.f, width * scale));
    }

    void oval(float x, float y, float rx, float ry, ImU32 col) const
    {
        draw->AddEllipseFilled(point(x, y), {rx * scale, ry * scale}, col);
    }

    void chevron(float x, float y, float dir, ImU32 col) const
    {
        ImVec2 path[] = {point(x - dir * 3, y - 6), point(x + dir * 3, y),
                         point(x - dir * 3, y + 6)};
        draw->AddPolyline(path, 3, col, std::max(1.5f, 2.8f * scale));
    }

    void icon(Icon kind, float x, float y, ImU32 col) const;
    void gear(float x, float y, float size) const;
    void sky(float width, float height) const;
};

} // namespace nabbit
