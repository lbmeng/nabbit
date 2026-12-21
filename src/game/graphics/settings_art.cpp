#include "settings_art.h"

#include <numbers>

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
        stroke(x - 7, y - 7, x + 7, y + 7, col, 4.5f);
        stroke(x - 7, y + 7, x + 7, y - 7, col, 4.5f);
        break;
    case Info:
        ring(x, y, 8.5f, col, 1.8f);
        dot(x, y - 3.5f, 1.2f, col);
        stroke(x, y, x, y + 5, col);
        break;
    }
}

void Canvas::gear(float x, float y, float size) const
{
    Canvas c = local(x, y, size / 30);
    auto teeth = [&](float offset, float extra, ImU32 fill) {
        c.dot(0, offset, 23 + extra, fill);
        for (int i = 0; i < 4; ++i) {
            float angle = i * std::numbers::pi_v<float> / 4;
            float dx = 23 * std::cos(angle), dy = 23 * std::sin(angle);
            c.stroke(-dx, offset - dy, dx, offset + dy, fill, 14 + 2 * extra);
            c.dot(-dx, offset - dy, 7 + extra, fill);
            c.dot(dx, offset + dy, 7 + extra, fill);
        }
    };
    teeth(3, 3, color(0x103e70));
    teeth(0, 3, color(0x103e70));
    teeth(2, 0, color(0xea790f));
    teeth(-1, 0, color(0xffcf21));
    c.ring(0, -1, 19, color(0xffea75), 2.5f);
    c.dot(0, 0, 12, color(0xffed88));
    c.dot(0, -2, 11, color(0xb45014));
    c.dot(0, -1, 9, color(0x163b62));
    c.dot(0, 1, 6.5f, color(0x79dfff));
    c.dot(-14, -19, 3, white);
}

static void cloud(const Canvas &c)
{
    auto layer = [&](float y, ImU32 fill) {
        c.box(-43, y - 12, 86, 24, 12, fill);
        c.dot(-22, y - 7, 15, fill);
        c.dot(-3, y - 13, 21, fill);
        c.dot(17, y - 7, 16, fill);
    };
    layer(4, color(0x53b8eb));
    layer(1, color(0xc6f3ff));
    layer(-3, color(0xffffff));
}

static void hill(const Canvas &c, float x, float top, float width, bool lime)
{
    float r = width / 2;
    c.box(x - r - 2, top - 2, width + 4, 108, r + 2, color(0x1b9670));
    c.gradient(x - r, top, width, 106, r, lime ? color(0xeaff66) : color(0x81fda2),
               lime ? color(0x69c526) : color(0x05b07d), ImDrawFlags_RoundCornersTop);
    c.oval(x - .38f * r, top + .47f * r, .15f * r, .23f * r, color(0xffffff, 151));
    c.oval(x + .39f * r, top + 1.15f * r, .2f * r, .3f * r, color(0x118535, 55));
    c.oval(x - .16f * r, top + 1.62f * r, .2f * r, .3f * r, color(0x118535, 50));
}

static void coin(const Canvas &c)
{
    c.oval(0, 1, 11, 15, color(0x844014));
    c.oval(0, 0, 10, 14, color(0xf1870b));
    c.oval(-1, -1, 9, 13, color(0xffdc17));
    c.oval(-1, -1, 6, 10, color(0xed8507));
    c.oval(-1, 0, 5, 9, color(0xffbf08));
    c.box(-2.5f, -7, 3, 14, 1.5f, color(0xfff383));
    c.oval(-5, -9, 2, 3, white);
}

static void flag(const Canvas &c)
{
    c.box(-3, 0, 6, 72, 3, color(0x1a517b));
    c.box(-1.5f, 0, 3, 72, 1.5f, white);
    c.dot(0, 0, 5.5f, color(0x85411a));
    c.dot(0, -.5f, 4, color(0xffcd1e));
    c.dot(-1, -2, 1.4f, white);
    c.box(2, 6, 44, 26, 2, color(0xbd2b30));
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 3; ++j)
            c.box(4 + i * 8, 8 + j * 7, 8, 7, 0, (i + j) % 2 ? white : color(0xff3935));
}

static void flower(const Canvas &c)
{
    c.stroke(0, 0, 0, 10, color(0x188435), 2);
    for (int i = 0; i < 5; ++i) {
        float a = i * 2 * std::numbers::pi_v<float> / 5;
        c.dot(4 * std::sin(a), -4 * std::cos(a), 3.4f, white);
    }
    c.dot(0, 0, 3, color(0xffae13));
}

void Canvas::sky(float width, float height) const
{
    gradient(0, 0, width, height, 24, color(0x0492ef), color(0x90f7ff),
             ImDrawFlags_RoundCornersTop);
    // Anchor the landscape to the right edge, preserving its aspect ratio in compact mode
    Canvas c = local(width, 0, height / 94);
    float time = (float)ImGui::GetTime();
    float drift = 8 * std::sin(time * .43f);
    cloud(c.local(-529 + drift, 45, .93f));
    cloud(c.local(-342 + drift, 28, .58f));
    cloud(c.local(-132 + drift, 34, .82f));
    for (int i = 0; i < 8; ++i) {
        float y = 43 + (i * 17) % 29;
        c.box(-640 + i * 81, y, 93, 92, 46, color(0x40bfd6, 176));
    }
    hill(c, -484, 26, 68, false);
    hill(c, -530, 55, 58, true);
    hill(c, -236, 19, 76, false);
    hill(c, -199, 48, 61, true);
    hill(c, -57, 50, 105, false);
    flag(c.local(-155, 16));
    for (int i = 0; i < 3; ++i) {
        float x = -415 + 33 * i;
        float y = (i == 1 ? 31 : 48) + 2.5f * std::sin(time * 3 - i * .7f);
        coin(c.local(x, y));
        float gleam = 3 + 2 * std::sin(time * 3 + i * 2);
        c.stroke(x + 9, y - 12 - gleam, x + 9, y - 12 + gleam, white);
        c.stroke(x + 9 - gleam, y - 12, x + 9 + gleam, y - 12, white);
    }
    for (int i = 0; i < 2; ++i) {
        float x = -316 + i * 28;
        c.box(x, 44, 29, 29, 5, color(0x99401c));
        c.gradient(x + 2, 46, 25, 23, 4, color(0xffc46e), color(0xec702b));
        c.box(x + 4, 49, 21, 3, 1, color(0xffe1a1));
        c.box(x + 3, 56, 23, 2, 0, color(0xba4b23));
        c.box(x + (i ? 10 : 17), 48, 2, 9, 0, color(0xba4b23));
        c.box(x + (i ? 17 : 10), 57, 2, 11, 0, color(0xba4b23));
    }
    for (float x : {-553.f, -464.f, -193.f, -90.f}) {
        for (int i = -1; i <= 1; ++i) {
            c.dot(x + 15 * i, 86, i ? 14 : 21, color(0x239949));
            c.dot(x + 15 * i, 84, i ? 12 : 18, color(0x72db30));
        }
    }
    for (float x : {-566.f, -448.f, -214.f, -105.f})
        flower(c.local(x, 76));
    box(0, height - 10, width, 10, 0, color(0x208844));
    box(0, height - 8, width, 5, 0, color(0x8ce331));
    box(0, height - 8, width, 2, 0, color(0xd7ff6c));
    for (float x = 0; x < width - 10; x += 18)
        stroke(x, height - 3, x + 6, height - 7, color(0x52bb24), 4);
}

} // namespace nabbit
