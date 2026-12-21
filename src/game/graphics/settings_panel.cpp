#include "settings_panel.h"
#include "desktop.h"
#include "settings_art.h"
#include "imgui_frame.h"
#include "settings_fonts.inl"

#include <cfloat>
#include <cstdio>
#include <cstring>
#include <numbers>

namespace {
using namespace nabbit;

constexpr struct Section {
    int first;
    Icon icon;
    const char *label, *title;
} sections[] = {
    {ROW_KEY_PLAYER, Devices, "设备", "玩家与设备"},
    {ROW_KEY_ACTION, Keyboard, "键鼠", "键盘与鼠标"},
    {ROW_PAD_ACTION, Buttons, "手柄", "手柄按键"},
    {ROW_VOLUME, Sound, "音频", "声音与输出"},
    {ROW_FPS, Screen, "画面", "图像质量"},
    {ROW_PAUSE_BACKGROUND, Window, "窗口", "显示与暂停"},
    {ROW_LANGUAGE, World, "语言和工具", "语言和工具"},
};

constexpr int section_count = IM_ARRAYSIZE(sections);
static int section_index(int row)
{
    for (int i = section_count - 1; i > 0; --i)
        if (row >= sections[i].first)
            return i;
    return 0;
}

static ImFont *regular, *bold;
static Uint64 previous;
static bool tried_fallback;

static void init()
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    tried_fallback = false;
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    // Vulkan attaches after the first frame has been built. Its vertex offsets
    // allow ImGui to split a large high-DPI panel into 16-bit index ranges.
    io.BackendFlags |=
        ImGuiBackendFlags_RendererHasTextures | ImGuiBackendFlags_RendererHasVtxOffset;
    io.Fonts->TexMinWidth = 2048;
    reset_pictures();
    regular = io.Fonts->AddFontFromMemoryCompressedBase85TTF(Regular_compressed_data_base85, 20);
    bold = io.Fonts->AddFontFromMemoryCompressedBase85TTF(Bold_compressed_data_base85, 20);
    ImGui::GetStyle().WindowPadding = {0, 0};
    ImGui::GetStyle().WindowBorderSize = 0;
}

// Static labels are embedded. A device can have a name outside that subset.
static void device_font(const char *name)
{
    if (tried_fallback)
        return;
    while (*name) {
        Uint32 c = SDL_StepUTF8(&name, nullptr);
        if (c < 128 || c > IM_UNICODE_CODEPOINT_MAX || bold->IsGlyphInFont((ImWchar)c))
            continue;
        tried_fallback = true;
        ImFontConfig cfg;
        cfg.MergeMode = true;
        cfg.DstFont = bold;
        cfg.Flags = ImFontFlags_NoLoadError;
        ImFontAtlas *fonts = ImGui::GetIO().Fonts;
        char path[1024];
        for (unsigned i = 0; desktop_device_font(i, path, sizeof path, &cfg.FontNo); ++i)
            if (fonts->AddFontFromFileTTF(path, 20, &cfg))
                break;
        break;
    }
}

struct Menu : Canvas {
    const SettingsPanel &state;
    SettingsCommand command{};
    const char *device_detail = nullptr;
    const char *physical_button = nullptr;
    bool compact;
    float width, height, header, footer, nav, body, right, mouse_x;
    int page;

    Menu(const SettingsPanel &panel, ImVec2 size)
        : state(panel), compact(size.x < 760 || size.y < 500), width(compact ? 650 : 960),
          height(compact ? 480 : 610), header(compact ? 70 : 94), footer(compact ? 54 : 68),
          nav(compact ? 74 : 218), body(nav + (compact ? 14 : 26)),
          right(width - (compact ? 14 : 26)), page(section_index(panel.row))
    {
        draw = ImGui::GetWindowDrawList();
        float margin = compact ? std::clamp(std::min(size.x, size.y) * .065f, 14.f, 36.f)
                               : std::clamp(size.y * .105f, 28.f, 210.f);
        scale = std::min((size.x - margin) / width, (size.y - margin) / height);
        scale = std::max(.1f, scale);
        left = std::round((size.x - width * scale) * .5f);
        top = std::round((size.y - height * scale) * .5f);
        mouse_x = (ImGui::GetMousePos().x - left) / scale;
    }

    // Clip at a character boundary. Device names are arbitrary UTF-8, including literal "##"
    bool text(float x, float y, float w, const char *str, float size, ImU32 col, bool heavy = false,
              float align = 0) const
    {
        ImFont *font = heavy ? bold : regular;
        size = std::round(size * scale * 1.25f);
        float span = w * scale;
        const char *end = str + std::strlen(str);
        float length = font->CalcTextSizeA(size, FLT_MAX, 0, str, end).x;
        bool shorten = length > span;
        if (shorten) {
            float dots = font->CalcTextSizeA(size, FLT_MAX, 0, "…").x;
            length =
                dots + font->CalcTextSizeA(size, std::max(0.f, span - dots), 0, str, end, &end).x;
        }
        ImVec2 p = point(x, y);
        p.x = std::round(p.x + std::max(0.f, span - length) * align);
        p.y = std::round(p.y - size * .5f);
        draw->AddText(font, size, p, col, str, end);
        if (shorten) {
            p.x += font->CalcTextSizeA(size, FLT_MAX, 0, str, end).x;
            draw->AddText(font, size, p, col, "…");
        }
        return shorten;
    }

    bool button(const char *name, float x, float y, float w, float h) const
    {
        ImGui::SetCursorScreenPos(point(x, y));
        return ImGui::InvisibleButton(name, {w * scale, h * scale});
    }

    float title(float x, float mid, const char *str) const
    {
        float step = compact ? 30 : 40;
        float size = std::round(step * 1.39f * scale);
        int n = 0;
        while (*str) {
            const char *start = str;
            SDL_StepUTF8(&str, nullptr);
            ImVec2 origin = point(x, mid + (n % 2 ? 1 : -1));
            origin.y -= size * .5f;
            float border = std::max(1.f, step * scale * .08f);
            auto stamp = [&](float dx, float dy, ImU32 col) {
                draw->AddText(bold, size, {origin.x + dx * border, origin.y + dy * border}, col,
                              start, str);
            };
            for (int i = 0; i < 16; ++i) {
                float a = i * std::numbers::pi_v<float> / 8;
                float dx = std::cos(a), dy = std::sin(a);
                stamp(dx, dy, color(0x0b335b));
                if (dy >= 0)
                    stamp(dx, dy + .77f, color(0x0b335b));
            }
            stamp(0, 0, n < 2 ? white : color(0xffed4a));
            x += step;
            ++n;
        }
        return x;
    }

    void banner()
    {
        draw->PushClipRect(point(0, 0), point(width, header), true);
        if (!picture(Picture::SettingsBackground, 0, 0, width, header, 24,
                     ImDrawFlags_RoundCornersTop))
            sky(width, header);
        draw->PopClipRect();
        float mid = header * .5f - 5, cx = compact ? 35 : 48;
        gear(cx, mid, compact ? 21 : 28);
        float end = title(compact ? 66 : 90, mid, state.max_players ? "连接控制器" : "游戏设置");
        if (!compact) {
            box(end + 11, mid - 10, 88, 29, 14, color(0x123867));
            box(end + 11, mid - 12, 88, 27, 14, white);
            box(end + 13, mid - 10, 84, 23, 12, color(0xef3129));
            text(end + 13, mid, 84, "N A B B I T", 14, white, true, .5f);
        }
        float x = width - 43;
        if (button("close", x - 23, mid - 23, 46, 46))
            command = {MENU_CLOSE, state.row};
        if (ImGui::IsItemActive())
            mid += 2;
        bool hover = ImGui::IsItemHovered();
        dot(x, mid + 3, 24, color(0x163f6d));
        dot(x, mid, 23, white);
        dot(x, mid, 20, color(0xb6251b));
        dot(x, mid - 2, 18, hover ? color(0xff7f24) : color(0xff373a));
        oval(x - 7, mid - 15, 4, 1.6f, color(0xffffff, 165));
        icon(Close, x, mid - 1);
    }

    void navigation()
    {
        float available = height - header - footer;
        float gap = compact ? 6 : 8, pad = compact ? 10 : 14;
        float step = (available - 2 * pad + gap) / section_count;
        gradient(0, header, nav, available, 0, color(0x0089e7), color(0x0665c3));
        dots(0, header + 6, nav, available - 8, 18, color(0xffffff, 24));
        stroke(nav, header, nav, height - footer, color(0x105aaa), 3);
        stroke(nav + 2, header, nav + 2, height - footer, white, 2);
        for (int i = 0; i < section_count; ++i) {
            ImGui::PushID(i);
            float y = header + pad + i * step, h = step - gap, mid = y + h * .5f;
            bool active = page == i, locked = state.max_players && i;
            if (button("category", pad, y, nav - 2 * pad, h) && !locked)
                command = {MENU_SELECT, sections[i].first};
            bool hover = ImGui::IsItemHovered() && !locked;
            if (active) {
                float w = nav - 2 * pad, r = h * .44f;
                box(pad - 2, y + 1, w + 4, h + 4, r + 2, color(0x024d9c));
                cap(pad, y, w, h - 2, r, color(0xff6040), color(0xea201f), color(0xbc201e));
                outline(pad - 1, y - 1, w + 2, h + 2, r + 1, white, 2.5f);
                if (!compact)
                    arrow(nav - 34, mid, 1, gold);
            } else if (hover) {
                box(pad, y, nav - 2 * pad, h, h * .45f, color(0xffffff, 47));
            }
            float cx = compact ? nav * .5f : 45;
            icon(sections[i].icon, cx, mid);
            if (!compact) {
                text(71, mid + 1.7f, 107, sections[i].label, 21,
                     active ? color(0xa81b16) : color(0x055099), true);
                text(71, mid, 107, sections[i].label, 21, white, true);
            }
            if (locked)
                box(0, y - 3, nav, h + gap, 0, color(0x0666b6, 137));
            ImGui::PopID();
        }
    }

    void heading(float mid) const
    {
        const Section &section = sections[page];
        char request[128];
        const char *title = section.title;
        if (state.max_players) {
            std::snprintf(request, sizeof request, "需要 %u 至 %u 名玩家", state.min_players,
                          state.max_players);
            title = request;
        }
        float size = compact ? 23 : 25;
        text(body + 2, mid, 300, title, size, ink, true);
        float after =
            body + 20
            + bold->CalcTextSizeA(std::round(size * scale * 1.25f), FLT_MAX, 0, title).x / scale;
        if (section.first == ROW_PAD_ACTION) {
            text(body + 204, mid, right - body - 204, state.items[ROW_DEVICE].text, 17, muted, true,
                 1);
            return;
        }
        bool players = section.first == ROW_KEY_PLAYER;
        for (float x = after; x < right - (players ? 200 : 3); x += 9)
            dot(x, mid + 1, 1.9f, color(0xe5c58d));
        if (players) {
            constexpr ImU32 colors[] = {red, color(0x159c53), blue, color(0xbd7900)};
            for (int i = 0; i < 4; ++i) {
                bool connected = state.player_mask & (1u << i);
                float x = right - (4 - i) * 48 + 6;
                char label[] = {'P', (char)('1' + i), 0};
                box(x, mid - 12, 42, 27, 13, connected ? color(0x163b5d) : color(0xcac5b9));
                box(x, mid - 14, 42, 26, 13, connected ? colors[i] : color(0xeee9db));
                outline(x, mid - 14, 42, 26, 13, connected ? white : color(0xdad0be), 1.4f);
                text(x, mid - 1, 42, label, 17, connected ? white : muted, true, .5f);
            }
        }
    }

    void level(const SettingsItem &item, int row, float mid, float start, float finish, bool active)
    {
        float w = finish - start;
        int value = item.value;
        float press = (ImGui::GetIO().MouseClickedPos[0].x - left) / scale;
        if ((ImGui::IsItemActive() || ImGui::IsItemDeactivated()) && press >= start - 10
            && press <= finish + 10) {
            float fraction = std::clamp((mouse_x - start) / w, 0.f, 1.f);
            value = (int)std::round(fraction * item.maximum / item.step) * item.step;
            // Commit once on release so a drag never writes the settings file on every frame
            if (ImGui::IsItemDeactivated() && ImGui::IsMouseReleased(0))
                command = {MENU_LEVEL, row, value};
        }
        float amount = w * value / item.maximum;
        box(start - 2, mid - 7, w + 4, 14, 7, color(0x5883a7));
        box(start, mid - 5, w, 10, 5, color(0xe2eff2));
        if (amount > 0)
            gradient(start, mid - 5, amount, 10, 5, color(0x3bdeff), color(0x0079e7));
        float knob = start + amount;
        dot(knob, mid + 1, 11, ink);
        dot(knob, mid - 1, 10, white);
        dot(knob, mid - 1, 8, active ? red : blue);
        oval(knob - 2, mid - 4, 3, 2, color(0xffffff, 195));
        char number[32];
        std::snprintf(number, sizeof number, item.maximum == 100 ? "%d%%" : "%d", value);
        text(finish + 15, mid, 73, number, 18, active ? ink : color(0x085cae), true, 1);
    }

    void row(int index, float y, float h)
    {
        const SettingsItem &item = state.items[index];
        ImGui::PushID(index + section_count);
        float w = right - body;
        bool active = index == state.row;
        bool clicked = button("row", body, y, w, h);
        if (ImGui::IsItemActive() && !item.disabled && item.kind != LEVEL)
            y += 2;
        float mid = y + h * .5f;
        bool hover = ImGui::IsItemHovered();
        bool twice = ImGui::IsItemActivated() && ImGui::IsMouseDoubleClicked(0);
        bool enabled = !item.disabled;
        if (clicked)
            command = {MENU_SELECT, index};
        if (active) {
            box(body - 2, y + 1, w + 4, h + 3, 16, color(0xcf8413));
            cap(body - 1, y - 1, w + 2, h + 1, 15, color(0xfff379), color(0xffcc1e),
                color(0xee9e05));
            // Keep a pointer as a second focus cue for players who cannot distinguish the fills
            float cursor = body + 1;
            local(cursor, mid + 1, 1.65f).arrow(0, 0, 1, color(0xac5720));
            local(cursor, mid - 1, 1.65f).arrow(0, 0, 1, white);
            local(cursor, mid - 1, 1.25f).arrow(0, 0, 1, red);
        } else {
            ImU32 base = hover ? color(0x64a4df) : color(0xe0ceb1);
            ImU32 fill = hover ? color(0xe9f7ff) : enabled ? white : color(0xf5f1e6);
            box(body, y + 2, w, h, 14, base);
            box(body, y, w, h, 14, fill);
            outline(body, y, w, h, 14, base, 1.5f);
        }
        ImU32 fg = enabled || active ? ink : color(0x747886);
        ImU32 value = active ? ink : enabled ? color(0x085cae) : color(0x767a85);
        float start = body + (compact ? 19 : 23);
        float controls = right - (compact ? 253 : 308);
        if (item.kind == CHOICE)
            controls = right - 328;
        float font = compact ? 19 : 20;
        text(start, mid, (item.kind == ACTION ? right - 133 : controls - 5) - start, item.label,
             font, fg, true);
        if (index == ROW_RESOLUTION || index == ROW_LANGUAGE) {
            float x = start + (index == ROW_LANGUAGE ? 156 : 120);
            if (!compact || index == ROW_RESOLUTION) {
                box(x, mid - 11, 72, 22, 11, active ? color(0xfff8cc) : color(0xffeadb));
                text(x, mid, 72, "重启生效", 14, color(0xb6370c), true, .5f);
            }
        }
        switch (item.kind) {
        case CHOICE:
            if (enabled) {
                arrow(controls + 16, mid, -1, active ? red : blue);
                arrow(right - 23, mid, 1, active ? red : blue);
                if (clicked && mouse_x >= controls)
                    command = {mouse_x < controls + 42 ? MENU_PREVIOUS : MENU_NEXT, index};
                else if (twice && mouse_x < controls)
                    command = {MENU_ACTIVATE, index};
            }
            if (text(controls + 34, mid, right - controls - 74, item.text, 18, value, true, .5f)
                && active && (index == ROW_DEVICE || index == ROW_AUDIO_DEVICE))
                device_detail = item.text;
            break;
        case LEVEL:
            level(item, index, mid, controls + 12, right - 110, active);
            break;
        case TOGGLE: {
            float x = right - 76;
            ImU32 base = item.value ? color(0x137b42) : color(0x8294a6);
            cap(x, mid - 14, 56, 28, 14, item.value ? color(0x4ad758) : color(0xc6d7e4),
                item.value ? color(0x1aab4d) : color(0x9cb3ca), base, 1.5f);
            float thumb = x + (item.value ? 42 : 14);
            dot(thumb, mid + 1, 11, base);
            dot(thumb, mid - 1, 10.5f, white);
            if (item.value) {
                stroke(x + 10, mid, x + 15, mid + 5, white, 3);
                stroke(x + 15, mid + 5, x + 23, mid - 5, white, 3);
            } else {
                stroke(x + 34, mid, x + 45, mid, white, 3);
            }
            if (clicked)
                command = {MENU_ACTIVATE, index};
            break;
        }
        case BINDING: {
            char label[64];
            const char *binding = item.text;
            if (index == ROW_PAD_BIND && physical_button) {
                std::snprintf(label, sizeof label, "%sXbox %s", item.value == -1 ? "默认  ·  " : "",
                              physical_button);
                binding = label;
            }
            box(controls, mid - 15, right - controls - 15, 30, 9,
                active ? color(0xfff9cc) : color(0xe7f4ff));
            outline(controls, mid - 15, right - controls - 15, 30, 9,
                    active ? color(0xf4a519) : color(0xa8cdea));
            text(controls + 9, mid, right - controls - 33, binding, 17, value, true, .5f);
            if (clicked && enabled)
                command = {MENU_ACTIVATE, index};
            break;
        }
        case ACTION:
            text(right - 124, mid, 74, item.text, 16, value, true, 1);
            if (enabled)
                arrow(right - 23, mid, 1, active ? red : blue);
            if (clicked && enabled)
                command = {MENU_ACTIVATE, index};
            break;
        }
        ImGui::PopID();
    }

    // The diagram follows the game's logical layout even when physical controls are remapped
    void controller(float cx, float cy, float zoom)
    {
        int selected = state.items[ROW_PAD_ACTION].value;
        auto target = [&](int action, float x, float y, float w, float h) {
            ImGui::PushID(action);
            if (button("pad", cx + (x - w / 2) * zoom, cy + (y - h / 2) * zoom, w * zoom, h * zoom))
                command = {MENU_PAD_ACTION, ROW_PAD_ACTION, action};
            bool hover = ImGui::IsItemHovered();
            ImGui::PopID();
            return selected == action || hover;
        };
        Canvas c = local(cx, cy, zoom);
        auto symbol = [&](float x, float y, const char *label, float size, bool active) {
            text(cx + (x - 15) * zoom, cy + y * zoom, 30 * zoom, label, size * zoom,
                 active ? ink : white, true, .5f);
        };
        c.pad_shell();
        for (int side = 0; side < 2; ++side) {
            float x = side ? 79 : -79;
            for (int i = 0; i < 2; ++i) {
                float y = -42.f - 17 * i;
                bool on = target(6 + 2 * i + side, x, y, 52, 15);
                c.box(x - 26, y - 7, 52, 17, 6, on ? red : ink);
                c.box(x - 24, y - 5.5f, 48, 14, 5, on ? gold : color(0x326494));
                symbol(x, y, i ? (side ? "ZR" : "ZL") : (side ? "R" : "L"), 13, on);
            }
        }
        for (int side = 0; side < 2; ++side) {
            float x = side ? 45 : -45;
            bool on = target(4 + side, x, 11, 35, 35);
            c.dot(x, 11, 19, on ? red : ink);
            c.dot(x, 10, 16, on ? gold : color(0x6795bb));
            c.dot(x, 10, 13, on ? color(0xffe778) : color(0x285282));
            c.ring(x, 9, 10, on ? color(0xf29418) : color(0x507fae), 1.5f);
            x = side ? 18 : -18;
            on = target(side ? 10 : 11, x, -15, 20, 20);
            c.dot(x, -15, 11, on ? red : ink);
            c.dot(x, -15, 9, on ? gold : color(0x326494));
            symbol(x, -15, side ? "+" : "−", 16, on);
        }
        constexpr ImU32 colors[] = {color(0xe92e29), color(0x0d9345), color(0x0076d7),
                                    color(0x8857c8)};
        const char *const faces[] = {"A", "B", "X", "Y"};
        const int offsets[][2] = {{1, 0}, {0, 1}, {0, -1}, {-1, 0}};
        const int dpad[] = {14, 15, 13, 12};
        c.dot(-90, 1, 25, color(0xd1e6f3));
        c.box(-97, -6, 14, 14, 2, ink);
        for (int i = 0; i < 4; ++i) {
            float x = offsets[i][0], y = offsets[i][1];
            float fx = 90 + 17 * x, fy = 1 + 17 * y;
            bool face = target(i, fx, fy, 17, 17);
            bool direction = target(dpad[i], -90 + x * 15, 1 + y * 15, 15, 15);
            c.dot(fx, fy, face ? 12 : 11, face ? red : ink);
            c.dot(fx, fy - .5f, 9.3f, face ? gold : colors[i]);
            symbol(fx, fy - 1, faces[i], 14, face);
            c.box(-97 + x * 15, -6 + y * 15, 14, 14, 3, direction ? red : ink);
            if (direction)
                c.box(-95 + x * 15, -4 + y * 15, 10, 10, 2, gold);
        }
    }

    bool xbox_controller(float top, float space)
    {
        const bool legacy = state.model == NABBIT_PAD_XBOX360;
        const float native_height = legacy ? 410 : 454;
        const float zoom = (space - 18) / native_height;
        float center = (body + right) * .5f, left = center - 250 * zoom;
        float y = top + 3;
        box(body, y, right - body, space - 13, 15, white);
        if (!picture(legacy ? Picture::Xbox360 : Picture::XboxOne, left, y, 500 * zoom,
                     native_height * zoom))
            return false;

        // Photo coordinates are in the original 500-pixel thumbnails. Shoulder
        // buttons and triggers sit behind the controller and use the side keys.
        static const struct {
            int code;
            const char *name;
            int x360, y360, xone, yone;
        } keys[] = {
            {100, "LT"},
            {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER + 1, "LB"},
            {SDL_GAMEPAD_BUTTON_LEFT_STICK + 1, "LS", 174, 39, 132, 147},
            {SDL_GAMEPAD_BUTTON_BACK + 1, "View", 251, 79, 198, 135},
            {SDL_GAMEPAD_BUTTON_DPAD_LEFT + 1, "←", 173, 114, 186, 217},
            {SDL_GAMEPAD_BUTTON_DPAD_UP + 1, "↑", 195, 104, 201, 191},
            {SDL_GAMEPAD_BUTTON_DPAD_DOWN + 1, "↓", 187, 140, 215, 231},
            {SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1, "→", 211, 127, 228, 204},
            {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER + 1, "RB"},
            {101, "RT"},
            {SDL_GAMEPAD_BUTTON_START + 1, "Menu", 333, 102, 256, 117},
            {SDL_GAMEPAD_BUTTON_RIGHT_STICK + 1, "RS", 305, 138, 316, 153},
            {SDL_GAMEPAD_BUTTON_WEST + 1, "X", 378, 109, 302, 103},
            {SDL_GAMEPAD_BUTTON_NORTH + 1, "Y", 424, 92, 314, 68},
            {SDL_GAMEPAD_BUTTON_SOUTH + 1, "A", 392, 144, 341, 124},
            {SDL_GAMEPAD_BUTTON_EAST + 1, "B", 441, 129, 353, 90},
        };
        int selected = state.items[ROW_PAD_ACTION].value;
        float step = (space - 28) / 4;
        float key_width = compact ? 62 : 74;
        for (int i = 0; i < IM_ARRAYSIZE(keys); ++i) {
            const auto &key = keys[i];
            bool active = state.inputs[selected] == key.code;
            int action = -1;
            for (int j = 0; j < 16; ++j)
                if (state.inputs[j] == key.code) {
                    action = j;
                    break;
                }
            float x = center + (i < 8 ? -1 : 1) * (right - body) * .31f;
            x += (i % 2 ? 4 : -key_width - 4);
            float ky = y + 6 + (i / 2 % 4) * step;
            float px = left + (legacy ? key.x360 : key.xone) * zoom;
            float py = y + (legacy ? key.y360 : key.yone) * zoom;
            ImGui::PushID(i);
            bool clicked = button("physical", x, ky, key_width, step - 4);
            bool hover = ImGui::IsItemHovered();
            if (key.xone) {
                float radius = zoom * 15;
                clicked |= button("photo", px - radius, py - radius, radius * 2, radius * 2);
                hover |= ImGui::IsItemHovered();
            }
            if (clicked && action >= 0)
                command = {MENU_PAD_ACTION, ROW_PAD_ACTION, active ? selected : action};
            bool lit = active || (hover && action >= 0);
            cap(x, ky, key_width, step - 6, 9, lit ? color(0xfff28d) : white,
                lit ? gold : color(0xdaeeff), lit ? color(0xe89107) : color(0x8faccc), 2);
            const char *name = legacy && i == 3 ? "Back" : legacy && i == 10 ? "Start" : key.name;
            if (active)
                physical_button = name;
            text(x, ky + (step - 6) * .5f, key_width, name, 16, action < 0 ? muted : ink, true,
                 .5f);
            if (lit && key.xone) {
                float radius = std::max(6.f, zoom * 22);
                ring(px, py, radius + 1, ink, 4);
                ring(px, py, radius, gold, 2.5f);
            }
            ImGui::PopID();
        }
        return true;
    }

    void content()
    {
        int first = sections[page].first,
            end = page + 1 < section_count ? sections[page + 1].first : ROW_COUNT;
        float start = header + (compact ? 50 : 66);
        float bottom = height - footer - (compact ? 45 : 61);
        bool xbox = state.model == NABBIT_PAD_XBOX360 || state.model == NABBIT_PAD_XBOX_ONE;
        float diagram = first == ROW_PAD_ACTION && state.model != NABBIT_PAD_NONE
                            ? (bottom - start) * (xbox ? .54f : .43f)
                            : 0;
        float step = std::min(compact ? 58.f : 72.f, (bottom - start - diagram) / (end - first));
        // Skip the area hidden by opaque rows when drawing the paper pattern
        float below = start + diagram + (end - first) * step;
        dots(nav, header + 6, width - nav, start + diagram - header - 6, 22, color(0xdaa93e, 36));
        dots(nav, below, width - nav, height - footer - below - 4, 22, color(0xdaa93e, 36));
        heading((header + start) * .5f);
        if (diagram) {
            if (!xbox || !xbox_controller(start, diagram))
                controller((right + body) / 2, start + diagram * .48f, diagram / 143);
            start += diagram;
        }
        for (int i = first; i < end; ++i)
            row(i, start + (i - first) * step, step - (compact ? 6 : 9));
        const SettingsItem &item = state.items[state.row];
        const char *hint = item.disabled ? "请先连接手柄。" : item.help;
        if (state.max_players)
            hint = "从玩家 1 开始依次分配。人数满足后自动返回。";
        if (state.failed)
            hint = "保存失败，原设置保持不变。请检查用户目录。";
        float mid = height - footer - (compact ? 25 : 34);
        ImU32 col = state.failed ? color(0xbe2c17) : muted;
        icon(Info, body + 11, mid);
        if (device_detail && !state.failed && !state.max_players)
            text(body + 31, mid, right - body - 31, device_detail, 16, col, true);
        else
            text(body + 31, mid, right - body - 31, hint, 16, col);
    }

    void key_hint(float x, float w, const char *keys, const char *name, SettingsAction action)
    {
        float y = height - footer * .5f;
        bool clickable = action != MENU_NONE;
        bool hit = clickable && button(keys, x - 6, y - 20, w + 58, 40);
        bool hover = clickable && ImGui::IsItemHovered();
        if (clickable && ImGui::IsItemActive())
            y += 2;
        if (hit)
            command = {action, state.row};
        bool back = action == MENU_CLOSE;
        bool accept = action == MENU_ACTIVATE || hover;
        ImU32 a = accept ? color(0xfff593) : back ? color(0xff6453) : white;
        ImU32 b = accept ? color(0xffcb08) : back ? red : color(0xd9efff);
        cap(x, y - 14, w, 27, w == 30 ? 14 : 8, a, b, color(0x083d84));
        text(x, y - 1, w, keys, 16, back && !hover ? white : ink, true, .5f);
        text(x + w + 8, y, 73, name, 17, hover ? gold : white, true);
    }

    void hints()
    {
        float y = height - footer;
        gradient(0, y, width, footer, 24, color(0x0d76cc), color(0x0656af),
                 ImDrawFlags_RoundCornersBottom);
        stroke(0, y, width, y, color(0x074e9d), 3);
        stroke(0, y + 2, width, y + 2, color(0x4daaf4), 2);
        const SettingsItem &item = state.items[state.row];
        bool pad = state.gamepad;
        if (!compact && !state.max_players)
            key_hint(26, 62, pad ? "LB RB" : "Tab", "分类", MENU_NONE);
        float x = compact ? 17 : 152;
        key_hint(x, 46, "↑ ↓", "选择", MENU_NONE);
        key_hint(x + 102, 46, "← →", "调整", MENU_NONE);
        key_hint(x + 207, pad ? 30 : 61, pad ? "A" : "Enter", "确认", MENU_ACTIVATE);
        if (!item.disabled && item.resettable) {
            if (!compact && item.kind == BINDING)
                key_hint(543, pad ? 30 : 45, pad ? "Y" : "Del", "清除", MENU_CLEAR);
            key_hint(width - 278, pad ? 30 : 60, pad ? "X" : "Home", "恢复此项", MENU_RESET);
        }
        key_hint(width - 111, pad ? 30 : 47, pad ? "B" : "Esc", state.max_players ? "取消" : "返回",
                 MENU_CLOSE);
    }

    void capture() const
    {
        bool pad = state.capture == CAPTURE_PAD;
        float cx = width * .5f, cy = height * .5f;
        box(0, 0, width, height, 24, color(0x062044, 174));
        box(cx - 215, cy - 108, 430, 230, 26, color(0x082f5a));
        cap(cx - 211, cy - 112, 422, 224, 22, white, color(0xfff4d4), color(0xe4ab49), 5);
        outline(cx - 212, cy - 113, 424, 226, 23, white, 4);
        dot(cx, cy - 76, 36, ink);
        dot(cx, cy - 78, 35, white);
        dot(cx, cy - 78, 31, blue);
        local(cx, cy - 78, 1.48f).icon(pad ? Devices : Keyboard, 0, 0);
        text(cx - 190, cy - 14, 380, pad ? "请按手柄按钮或扳机" : "请按键盘或鼠标按钮", 26, ink,
             true, .5f);
        char action[256];
        std::snprintf(action, sizeof action, "当前动作  ·  %s",
                      state.items[pad ? ROW_PAD_ACTION : ROW_KEY_ACTION].text);
        text(cx - 185, cy + 25, 370, action, 20, color(0xbb3615), true, .5f);
        cap(cx - 52, cy + 55, 51, 28, 8, white, color(0xe0f6ff), color(0x678aab));
        text(cx - 52, cy + 69, 51, "Esc", 17, ink, true, .5f);
        text(cx + 9, cy + 70, 56, "取消", 18, muted, true);
    }

    SettingsCommand paint()
    {
        frame.left = left;
        frame.top = top;
        frame.right = left + width * scale;
        frame.bottom = top + height * scale;
        frame.radius = 24 * scale;
        draw->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, color(0x072344, 130));
        for (int i = 1; i <= 8; ++i)
            box(-i * 2, 6 - i, width + 4 * i, height + 3 * i, 24 + i * 2, color(0x09071b, 15));
        box(-7, -6, width + 14, height + 19, 31, color(0x073969));
        box(-5, -4, width + 10, height + 12, 29, color(0x84c9f0));
        box(-5, -5, width + 10, height + 10, 29, white);
        box(0, 0, width, height, 24, color(0xfff7dc));
        if (state.capture)
            ImGui::BeginDisabled();
        banner();
        navigation();
        content();
        hints();
        if (state.capture) {
            ImGui::EndDisabled();
            capture();
        }
        outline(0, 0, width, height, 24, color(0x07559b), 2);
        return command;
    }
};
} // namespace

int nabbit_panel_category(int row, int direction)
{
    return sections[(section_index(row) + direction + section_count) % section_count].first;
}

void nabbit_panel_event(SDL_Window *window, const SDL_Event *event)
{
    std::lock_guard guard(nabbit::frame.lock);
    if (!ImGui::GetCurrentContext())
        init();
    ImGuiIO &io = ImGui::GetIO();
    if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST
        || event->type == SDL_EVENT_WINDOW_FOCUS_GAINED) {
        io.AddFocusEvent(event->type == SDL_EVENT_WINDOW_FOCUS_GAINED);
    } else if (event->type == SDL_EVENT_WINDOW_MOUSE_LEAVE) {
        io.AddMousePosEvent(-FLT_MAX, -FLT_MAX);
    } else if (event->type == SDL_EVENT_MOUSE_MOTION || event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
               || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        int w, h, pw, ph;
        if (!SDL_GetWindowSize(window, &w, &h) || !SDL_GetWindowSizeInPixels(window, &pw, &ph) || !w
            || !h)
            return;
        bool motion = event->type == SDL_EVENT_MOUSE_MOTION;
        io.AddMousePosEvent((motion ? event->motion.x : event->button.x) * pw / w,
                            (motion ? event->motion.y : event->button.y) * ph / h);
        if (!motion && event->button.button == SDL_BUTTON_LEFT)
            io.AddMouseButtonEvent(0, event->type == SDL_EVENT_MOUSE_BUTTON_DOWN);
    }
}

SettingsCommand nabbit_panel_update(SDL_Window *window, const SettingsPanel *panel)
{
    int w, h;
    if (!SDL_GetWindowSizeInPixels(window, &w, &h) || w <= 0 || h <= 0
        || (SDL_GetWindowFlags(window) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)))
        return {};
    using nabbit::frame;
    std::lock_guard guard(frame.lock);
    if (!ImGui::GetCurrentContext())
        init();
    ImGuiIO &io = ImGui::GetIO();
    // Age font textures in presented frames, not in faster SDL polling ticks
    if (frame.pending && io.BackendRendererUserData)
        return {};
    device_font(panel->items[ROW_DEVICE].text);
    device_font(panel->items[ROW_AUDIO_DEVICE].text);
    Uint64 now = SDL_GetTicksNS();
    io.DeltaTime = std::clamp((now - previous) * 1e-9f, 1e-4f, .1f);
    previous = now;
    io.DisplaySize = {(float)w, (float)h};
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::Begin("Settings", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground
                     | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoNav);
    SettingsCommand command = Menu(*panel, io.DisplaySize).paint();
    ImGui::End();
    ImGui::Render();
    frame.pending = true;
    frame.visible = true;
    return command;
}

void nabbit_panel_hide(void)
{
    std::lock_guard guard(nabbit::frame.lock);
    nabbit::frame.visible = false;
    nabbit::frame.pending = false;
    if (ImGui::GetCurrentContext()) {
        ImGui::GetIO().ClearEventsQueue();
        ImGui::GetIO().ClearInputMouse();
    }
}

void nabbit_panel_quit(void)
{
    std::lock_guard guard(nabbit::frame.lock);
    // An attached backend is destroyed after the renderer has drained its submissions
    if (ImGui::GetCurrentContext() && !ImGui::GetIO().BackendRendererUserData)
        ImGui::DestroyContext();
}
