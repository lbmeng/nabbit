#include "settings_art.h"

#include <numbers>

namespace nabbit {

void Canvas::icon(Icon kind, float x, float y) const
{
    Canvas c = local(x, y);
    switch (kind) {
    case Devices: {
        ImVec2 pad[] = {
            c.point(-16, 6), c.point(-13, -6), c.point(-9, -10), c.point(9, -10),
            c.point(13, -6), c.point(16, 6),   c.point(15, 10),  c.point(11, 11),
            c.point(6, 6),   c.point(-6, 6),   c.point(-11, 11), c.point(-15, 10),
        };
        draw->AddConcavePolyFilled(pad, IM_ARRAYSIZE(pad), white);
        draw->AddPolyline(pad, IM_ARRAYSIZE(pad), ink, 2 * scale, ImDrawFlags_Closed);
        c.box(-11, -3, 9, 3, 1, ink);
        c.box(-8, -6, 3, 9, 1, ink);
        c.dot(5, 0, 2.3f, red);
        c.dot(9, -4, 2.3f, blue);
        break;
    }
    case Keyboard:
        c.box(-16, -11, 32, 22, 5, ink);
        c.box(-14, -9, 28, 18, 3, gold);
        for (int i = -2; i <= 2; ++i)
            for (int j = -1; j <= 0; ++j)
                c.box(5 * i - 1.5f, 4.5f * j - 2, 3, 3, .6f, ink);
        c.box(-8, 3, 16, 3, 1, ink);
        break;
    case Buttons: {
        const ImU32 tones[] = {color(0x5df27c), gold, white, red};
        for (int i = 0; i < 4; ++i) {
            int dx = (i % 2 ? 9 : 0) * (i < 2 ? -1 : 1);
            int dy = (i % 2 ? 0 : 9) * (i < 2 ? -1 : 1);
            c.dot(dx, dy, 6.6f, ink);
            c.dot(dx, dy, 4.5f, tones[i]);
            c.dot(dx - 1, dy - 1.5f, 1.5f, white);
        }
        break;
    }
    case Sound: {
        ImVec2 speaker[] = {c.point(-14, -5), c.point(-7, -5), c.point(0, -12),
                            c.point(0, 12),   c.point(-7, 5),  c.point(-14, 5)};
        draw->AddConcavePolyFilled(speaker, IM_ARRAYSIZE(speaker), gold);
        draw->AddPolyline(speaker, IM_ARRAYSIZE(speaker), ink, 2 * scale, ImDrawFlags_Closed);
        c.stroke(-7, -4, -7, 4, color(0xd96a07));
        for (int r : {7, 13}) {
            draw->PathArcTo(c.point(0, 0), r * scale, -.83f, .83f);
            draw->PathStroke(white, std::max(1.5f, scale * 3));
        }
        break;
    }
    case Screen:
        c.box(-9, 10, 18, 3, 1.5f, ink);
        c.box(-3, 5, 6, 6, 1, ink);
        c.box(-15, -12, 30, 21, 4, ink);
        c.box(-12, -9, 24, 15, 2, color(0x72edff));
        c.dot(6, -5, 2.5f, gold);
        c.box(-11, -1, 13, 6, 5, color(0x1ebd78));
        c.box(-4, 1, 15, 4, 3, color(0xabf943));
        break;
    case Window:
        c.box(-14, -12, 28, 24, 5, ink);
        c.box(-12, -10, 24, 20, 3, white);
        c.box(-12, -10, 24, 7, 2, red);
        c.dot(-8, -6.5f, 1.5f, white);
        c.dot(-3, -6.5f, 1.5f, white);
        c.box(-9, 0, 18, 2, 1, color(0x85b5d7));
        c.box(-9, 4, 12, 2, 1, color(0x85b5d7));
        break;
    case World:
        c.dot(0, 0, 14, ink);
        c.dot(0, 0, 12, color(0x49deff));
        c.box(-10, -9, 12, 8, 4, color(0x79d81e));
        c.box(-6, -3, 6, 12, 3, color(0x79d81e));
        c.box(3, -3, 8, 7, 3, color(0x79d81e));
        c.ring(0, 0, 12, white, 1.5f);
        c.oval(-6, -7, 3, 2, color(0xffffff, 192));
        break;
    case Close:
        c.stroke(-7, -7, 7, 7, white, 4.5f);
        c.stroke(-7, 7, 7, -7, white, 4.5f);
        break;
    case Info:
        c.dot(0, 0, 10, blue);
        c.dot(0, -4, 1.6f, white);
        c.box(-1.5f, -1, 3, 7, 1, white);
        break;
    }
}

void Canvas::arrow(float x, float y, int direction, ImU32 fill) const
{
    ImVec2 p[] = {point(x - direction * 5, y - 7), point(x + direction * 5, y),
                  point(x - direction * 5, y + 7)};
    if (direction < 0)
        std::swap(p[0], p[2]);
    draw->AddTriangleFilled(p[0], p[1], p[2], fill);
    draw->AddPolyline(p, 3, fill, std::max(1.f, 2.4f * scale), ImDrawFlags_Closed);
}

void Canvas::dots(float x, float y, float w, float h, float spacing, ImU32 fill) const
{
    for (int i = 0; i * spacing < h; ++i)
        for (float dx = (i % 2 ? .5f : 1.f) * spacing; dx < w - 3; dx += spacing)
            dot(x + dx, y + i * spacing, 1.8f, fill);
}

void Canvas::cap(float x, float y, float w, float h, float r, ImU32 top_color, ImU32 bottom,
                 ImU32 base, float depth) const
{
    box(x, y + depth, w, h, r, base);
    gradient(x, y, w, h, r, top_color, bottom);
    outline(x, y, w, h, r, base, 1.6f);
    outline(x + 2, y + 2, w - 4, h - 4, r - 2, color(0xffffff, 150), 1.6f);
}

void Canvas::pad_shell() const
{
    auto shell = [&](float offset) {
        Canvas c = local(0, offset);
        draw->PathLineTo(c.point(-83, -32));
        draw->PathLineTo(c.point(83, -32));
        draw->PathBezierCubicCurveTo(c.point(118, -32), c.point(124, 0), c.point(130, 40));
        draw->PathBezierCubicCurveTo(c.point(133, 72), c.point(110, 70), c.point(83, 36));
        draw->PathLineTo(c.point(-83, 36));
        draw->PathBezierCubicCurveTo(c.point(-110, 70), c.point(-133, 72), c.point(-130, 40));
        draw->PathBezierCubicCurveTo(c.point(-124, 0), c.point(-118, -32), c.point(-83, -32));
    };
    shell(4);
    draw->PathFillConcave(ink);
    shell(4);
    draw->PathStroke(ink, 3 * scale, ImDrawFlags_Closed);
    shell(0);
    draw->PathFillConcave(color(0x9fc8e3));
    shell(-5);
    draw->PathFillConcave(white);
    shell(-5);
    draw->PathStroke(ink, 3 * scale, ImDrawFlags_Closed);
    for (int side : {-1, 1}) {
        stroke(side * 105, 30, side * 117, 41, color(0xbbe3f7), 3);
        stroke(side * 107, 25, side * 119, 36, color(0xbbe3f7), 3);
    }
    for (int i = -2; i <= 2; ++i)
        for (int j = 0; j < 2; ++j)
            dot(i * 6, 9 + j * 6, 1.6f, color(0x88a9c3));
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
