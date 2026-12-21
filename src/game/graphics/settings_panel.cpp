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
    io.Fonts->TexMinWidth = 1024;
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
        float margin = compact ? 14 : std::clamp(size.y * .105f, 28.f, 210.f);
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
            for (int i = 0; i < 12; ++i) {
                float a = i * std::numbers::pi_v<float> / 6;
                float dx = std::cos(a), dy = std::sin(a);
                stamp(dx, dy, color(0x0b335b));
                if (dy >= 0)
                    stamp(dx, dy + .9f, color(0x0b335b));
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
        bool hover = ImGui::IsItemHovered();
        dot(x, mid + 3, 24, color(0x163f6d));
        dot(x, mid, 23, white);
        dot(x, mid, 20, color(0xb6251b));
        dot(x, mid - 2, 18, hover ? color(0xff7f24) : color(0xff373a));
        oval(x - 7, mid - 15, 4, 1.6f, color(0xffffff, 165));
        icon(Close, x, mid - 1, white);
    }

    void navigation()
    {
        float available = height - header - footer;
        float gap = compact ? 5 : 7, pad = compact ? 10 : 16;
        float step = (available - 2 * pad + gap) / section_count;
        box(0, header, nav, available, 0, color(0x1c1b36));
        stroke(nav, header, nav, height - footer, line, 1);
        for (int i = 0; i < section_count; ++i) {
            ImGui::PushID(i);
            float y = header + pad + i * step, h = step - gap, mid = y + h / 2;
            bool active = page == i, locked = state.max_players && i;
            if (button("category", pad, y, nav - 2 * pad, h) && !locked)
                command = {MENU_SELECT, sections[i].first};
            bool hover = ImGui::IsItemHovered() && !locked;
            if (active) {
                gradient(pad, y, nav - 2 * pad, h, 13, color(0x7453c7), color(0x583ca8));
                outline(pad, y, nav - 2 * pad, h, 13, color(0xb091ff, 130));
                if (!compact)
                    chevron(nav - 36, mid, 1, white);
            } else if (hover)
                box(pad, y, nav - 2 * pad, h, 13, color(0x363057));
            ImU32 fg = locked ? color(0x64607d) : (active || hover) ? white : muted;
            icon(sections[i].icon, compact ? nav * .5f : 45, mid, fg);
            if (!compact)
                text(72, mid, 101, sections[i].label, 20, fg, true);
            ImGui::PopID();
        }
    }

    void heading(float mid) const
    {
        if (state.max_players) {
            char title[128];
            std::snprintf(title, sizeof title, "需要 %u 至 %u 名玩家", state.min_players,
                          state.max_players);
            text(body, mid, 280, title, 22, white, true);
        } else {
            text(body, mid, 236, sections[page].title, compact ? 22 : 24, white, true);
        }
        if (page == 0) {
            for (int i = 0; i < 4; ++i) {
                bool connected = state.player_mask & (1u << i);
                float x = right - (4 - i) * 48 + 6;
                char label[] = {'P', (char)('1' + i), 0};
                box(x, mid - 13, 42, 26, 9, connected ? color(0x2e5759) : color(0x33334f));
                text(x, mid, 42, label, 16, connected ? color(0x84f1c0) : color(0x9999b8), true,
                     .5f);
            }
        } else if (page == 2) {
            text(body + 204, mid, right - body - 204, state.items[ROW_DEVICE].text, 17, muted, true,
                 1);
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
        box(start, mid - 4, w, 8, 4, active ? color(0x694811, 68) : color(0x17172c));
        if (amount > 0)
            box(start, mid - 4, amount, 8, 4, active ? ink : color(0xb49aff));
        dot(start + amount, mid + 1, 9, color(0x16132b, 90));
        dot(start + amount, mid, 8, white);
        char number[32];
        std::snprintf(number, sizeof number, item.maximum == 100 ? "%d%%" : "%d", value);
        text(finish + 15, mid, 73, number, 18, active ? ink : white, true, 1);
    }

    void row(int index, float y, float h)
    {
        const SettingsItem &item = state.items[index];
        ImGui::PushID(index + section_count);
        float mid = y + h * .5f, w = right - body;
        bool active = index == state.row;
        bool clicked = button("row", body, y, w, h);
        bool hover = ImGui::IsItemHovered();
        bool twice = ImGui::IsItemActivated() && ImGui::IsMouseDoubleClicked(0);
        bool enabled = !item.disabled;
        if (clicked)
            command = {MENU_SELECT, index};
        if (active) {
            box(body, y + 3, w, h, 12, color(0xa66219));
            gradient(body, y, w, h, 12, color(0xffe887), color(0xffc140));
            outline(body, y, w, h, 12, color(0xffed9b), 1.6f);
        } else {
            box(body, y, w, h, 12, hover ? color(0x48436d) : color(0x343253));
            outline(body, y, w, h, 12, hover ? color(0x9385d6) : color(0x464464));
        }
        ImU32 fg = active ? ink : enabled ? white : color(0x9a9ab6);
        ImU32 value = active ? ink : enabled ? color(0xe0dbff) : color(0x9495af);
        float start = body + (compact ? 15 : 20);
        float controls = right - (compact ? 253 : 308);
        if (item.kind == CHOICE)
            controls = right - 328;
        float font = compact ? 19 : 20;
        text(start, mid, (item.kind == ACTION ? right - 133 : controls - 5) - start, item.label,
             font, fg, active);
        if (index == ROW_RESOLUTION || index == ROW_LANGUAGE) {
            float x = start + (index == ROW_LANGUAGE ? 156 : 120);
            if (!compact || index == ROW_RESOLUTION) {
                box(x, mid - 11, 72, 22, 6, active ? color(0xa15b12, 55) : color(0x554977));
                text(x, mid, 72, "重启生效", 14, active ? ink : color(0xe3d9ff), true, .5f);
            }
        }
        switch (item.kind) {
        case CHOICE:
            if (enabled) {
                chevron(controls + 16, mid, -1, value);
                chevron(right - 23, mid, 1, value);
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
            float x = right - 71;
            box(x, mid - 13, 51, 26, 13,
                item.value ? color(0x207e68)
                : active   ? color(0x946a30)
                           : color(0x555477));
            dot(x + (item.value ? 38 : 13), mid, 10, white);
            if (item.value) {
                stroke(x + 9, mid, x + 13, mid + 4, white);
                stroke(x + 13, mid + 4, x + 20, mid - 4, white);
            }
            if (clicked)
                command = {MENU_ACTIVATE, index};
            break;
        }
        case BINDING:
            box(controls, mid - 15, right - controls - 15, 30, 8,
                active ? color(0xfff2b7) : color(0x22213a));
            text(controls + 9, mid, right - controls - 33, item.text, 17, value, true, .5f);
            if (clicked && enabled)
                command = {MENU_ACTIVATE, index};
            break;
        case ACTION:
            text(right - 124, mid, 74, item.text, 16, value, true, 1);
            if (enabled)
                chevron(right - 23, mid, 1, value);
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
        ImVec2 origin = point(cx, cy);
        Canvas c{draw, origin.x, origin.y, zoom * scale};
        auto symbol = [&](float x, float y, const char *label, float size, bool active) {
            text(cx + (x - 15) * zoom, cy + y * zoom, 30 * zoom, label, size * zoom,
                 active ? ink : white, true, .5f);
        };
        for (int sign : {-1, 1}) {
            int side = sign == 1;
            for (int i = 0; i < 2; ++i) {
                float x = sign * 79.f, y = -39.f - 16 * i;
                bool on = target(6 + 2 * i + side, x, y, 52, 15);
                c.box(x - 26, y - 7, 52, 15, 5, on ? gold : color(0x4c4972));
                symbol(x, y, i ? (side ? "ZR" : "ZL") : (side ? "R" : "L"), 12, on);
            }
        }
        draw->PathLineTo(c.point(-83, -32));
        draw->PathLineTo(c.point(83, -32));
        draw->PathBezierCubicCurveTo(c.point(118, -32), c.point(124, 0), c.point(130, 40));
        draw->PathBezierCubicCurveTo(c.point(133, 72), c.point(110, 70), c.point(83, 36));
        draw->PathLineTo(c.point(-83, 36));
        draw->PathBezierCubicCurveTo(c.point(-110, 70), c.point(-133, 72), c.point(-130, 40));
        draw->PathBezierCubicCurveTo(c.point(-124, 0), c.point(-118, -32), c.point(-83, -32));
        draw->PathFillConcave(color(0x504a79));
        for (int side = 0; side < 2; ++side) {
            float x = side ? 45 : -45;
            bool on = target(4 + side, x, 11, 35, 35);
            c.dot(x, 11, 19, color(0x201f3e));
            c.dot(x, 11, 15, on ? gold : color(0x766eab));
            c.ring(x, 11, 11, on ? ink : color(0xafa6e2), 1.4f);
            on = target(side ? 10 : 11, side ? 18 : -18, -15, 20, 20);
            c.dot(side ? 18 : -18, -15, 10, on ? gold : color(0x2d284e));
            symbol(side ? 18 : -18, -15, side ? "+" : "−", 16, on);
        }
        const char *const faces[] = {"A", "B", "X", "Y"};
        const int offsets[][2] = {{1, 0}, {0, 1}, {0, -1}, {-1, 0}};
        const int dpad[] = {14, 15, 13, 12};
        for (int i = 0; i < 4; ++i) {
            float x = offsets[i][0], y = offsets[i][1];
            bool face = target(i, 90 + 16 * x, 1 + 16 * y, 16, 16);
            bool direction = target(dpad[i], -90 + x * 15, 1 + y * 15, 15, 15);
            c.dot(90 + 16 * x, 1 + 16 * y, 10.5f, face ? gold : color(0x2d284e));
            symbol(90 + x * 16, 1 + y * 16, faces[i], 13, face);
            c.box(-97 + x * 15, -6 + y * 15, 14, 14, 3, direction ? gold : color(0x272343));
        }
        c.box(-97, -6, 14, 14, 2, color(0x272343));
    }

    void content()
    {
        int first = sections[page].first,
            end = page + 1 < section_count ? sections[page + 1].first : ROW_COUNT;
        float start = header + (compact ? 50 : 66);
        float bottom = height - footer - (compact ? 45 : 61);
        heading((header + start) * .5f);
        float available = bottom - start;
        if (first == ROW_PAD_ACTION) {
            float space = available * .43f;
            controller((right + body) / 2, start + space * .45f, space / 137);
            start += space;
        }
        float step = std::min(compact ? 58.f : 72.f, (bottom - start) / (end - first));
        for (int i = first; i < end; ++i)
            row(i, start + (i - first) * step, step - (compact ? 6 : 9));
        const SettingsItem &item = state.items[state.row];
        const char *hint = item.disabled ? "请先连接手柄。" : item.help;
        if (state.max_players)
            hint = "从玩家 1 开始依次分配。人数满足后自动返回。";
        if (state.failed)
            hint = "保存失败，原设置保持不变。请检查用户目录。";
        float mid = height - footer - (compact ? 25 : 34);
        ImU32 col = state.failed ? color(0xff968a) : muted;
        icon(Info, body + 11, mid, col);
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
        if (hit)
            command = {action, state.row};
        box(x, y - 13, w, 26, 7, hover ? gold : color(0x37344f));
        if (!hover)
            outline(x, y - 13, w, 26, 7, color(0x615e80));
        text(x, y, w, keys, 15, hover ? ink : white, true, .5f);
        text(x + w + 8, y, 73, name, 16, hover ? gold : muted);
    }

    void hints()
    {
        stroke(0, height - footer, width, height - footer, line, 1);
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
        box(0, 0, width, height, 24, color(0x09071c, 193));
        gradient(cx - 211, cy - 112, 422, 224, 22, color(0x493479), color(0x25223e));
        outline(cx - 211, cy - 112, 422, 224, 22, color(0xb89cff), 2);
        dot(cx, cy - 65, 25, gold);
        icon(pad ? Devices : Keyboard, cx, cy - 65, ink);
        text(cx - 190, cy - 9, 380, pad ? "请按手柄按钮或扳机" : "请按键盘或鼠标按钮", 25, white,
             true, .5f);
        char action[256];
        std::snprintf(action, sizeof action, "当前动作  ·  %s",
                      state.items[pad ? ROW_PAD_ACTION : ROW_KEY_ACTION].text);
        text(cx - 185, cy + 30, 370, action, 18, gold, true, .5f);
        text(cx - 185, cy + 76, 370, "Esc  取消", 17, muted, false, .5f);
    }

    SettingsCommand paint()
    {
        draw->AddRectFilled({0, 0}, ImGui::GetIO().DisplaySize, color(0x09071d, 151));
        for (int i = 1; i <= 8; ++i)
            box(-i * 2, 6 - i, width + 4 * i, height + 3 * i, 24 + i * 2, color(0x09071b, 15));
        box(0, 0, width, height, 24, color(0x211f3c));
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
        outline(0, 0, width, height, 24, color(0xafa0ed, 142), 1.8f);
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
