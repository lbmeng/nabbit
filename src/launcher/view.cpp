#include "save_format.h"
#include "view.h"
#include "cache.h"

#include "launcher_fonts.inl"
#include "misc/cpp/imgui_stdlib.h"

#include <algorithm>
#include <cmath>

namespace launcher {
namespace {

constexpr ImU32 rgb(unsigned v, unsigned alpha = 255)
{
    return IM_COL32(v >> 16, (v >> 8) & 255, v & 255, alpha);
}

constexpr ImU32 white = rgb(0xffffff), ink = rgb(0x163657), muted = rgb(0x546d86),
                blue = rgb(0x096ac0);
constexpr ImU32 sky = rgb(0xe9f3fd), border = rgb(0xc9dded), soft = rgb(0xf2f7fc);
constexpr ImU32 gold = rgb(0xffcf35), deep = rgb(0x0857a1);
constexpr ImGuiWindowFlags fixed =
    ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings;

void fallback(ImFont *font)
{
    ImFontConfig config;
    config.MergeMode = true;
    config.DstFont = font;
    config.Flags = ImFontFlags_NoLoadError;
    auto load = [&](const Path &path, int index) {
        config.FontNo = index;
        return fs::is_regular_file(path)
               && ImGui::GetIO().Fonts->AddFontFromFileTTF(utf8(path).c_str(), 16, &config);
    };
#ifdef _WIN32
    auto windows = SDL_getenv("WINDIR");
    auto dir = path_of(windows ? windows : "C:\\Windows") / "Fonts";
    for (auto name :
         {"msyh.ttc", "simsun.ttc", "mingliu.ttc", "meiryo.ttc", "malgun.ttf", "segoeui.ttf"})
        if (load(dir / name, 0))
            break;
#else
    if (!load("/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", 2))
        load("/usr/share/fonts/truetype/wqy/wqy-zenhei.ttc", 0);
#endif
}

template <class F> void attempt(Controller &app, F action)
{
    try {
        action();
    } catch (const std::exception &error) {
        app.report(error.what());
    }
}

} // namespace

Layout::Layout(float dpi, float w, float h)
{
    scale = std::min({dpi, w / 820.f, h / 600.f});
    width = w / scale;
    height = h / scale;
    compact = height < 690;
    margin = compact ? 14 : 20;
    header = compact ? 72 : 86;
    main_y = header + margin;
    panel_h = compact ? 346 : 400;
    right_w = std::clamp(width * .29f, 262.f, 338.f);
    left_w = width - right_w - 3 * margin;
    footer_y = main_y + panel_h + margin;
}

View::View(Controller &model, SDL_Window *parent, SDL_Texture *image)
    : app(model), window(parent), icon(image)
{
    auto &io = ImGui::GetIO();
    io.IniFilename = io.LogFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    regular = io.Fonts->AddFontFromMemoryCompressedBase85TTF(Regular_compressed_data_base85, 16);
    bold = io.Fonts->AddFontFromMemoryCompressedBase85TTF(Bold_compressed_data_base85, 16);
    fallback(regular);
    fallback(bold);
    io.FontDefault = regular;
    auto &style = ImGui::GetStyle();
    style.WindowPadding = {0, 0};
    style.WindowBorderSize = style.ChildBorderSize = 0;
    style.WindowRounding = 12;
    style.FrameRounding = style.PopupRounding = 7;
    style.PopupBorderSize = 1;
    style.FrameBorderSize = 1;
    style.ScrollbarSize = 11;
    style.DisabledAlpha = .62f;
    auto set = [&](ImGuiCol name, ImU32 col) {
        style.Colors[name] = ImGui::ColorConvertU32ToFloat4(col);
    };
    set(ImGuiCol_Text, ink);
    set(ImGuiCol_TextDisabled, muted);
    set(ImGuiCol_WindowBg, white);
    set(ImGuiCol_PopupBg, white);
    set(ImGuiCol_ChildBg, soft);
    set(ImGuiCol_FrameBg, soft);
    set(ImGuiCol_FrameBgHovered, rgb(0xe5f2ff));
    set(ImGuiCol_FrameBgActive, white);
    set(ImGuiCol_Border, border);
    set(ImGuiCol_BorderShadow, 0);
    set(ImGuiCol_ScrollbarBg, soft);
    set(ImGuiCol_ScrollbarGrab, rgb(0xacc9e2));
    set(ImGuiCol_Header, rgb(0xcfeaff));
    set(ImGuiCol_HeaderHovered, rgb(0xe1f2ff));
    set(ImGuiCol_HeaderActive, rgb(0xb2dcff));
    set(ImGuiCol_Button, rgb(0xdbeeff));
    set(ImGuiCol_ButtonHovered, rgb(0xb3dbff));
    set(ImGuiCol_ButtonActive, rgb(0x97cbff));
    set(ImGuiCol_ModalWindowDimBg, rgb(0x052547, 150));
    set(ImGuiCol_NavCursor, rgb(0xff8521));
    set(ImGuiCol_TextSelectedBg, rgb(0x83c9ff));
}

ImVec2 View::point(float x, float y) const
{
    return {std::round(origin.x + x * scale), std::round(origin.y + y * scale)};
}

void View::box(float x, float y, float w, float h, ImU32 color, float r)
{
    ImGui::GetWindowDrawList()->AddRectFilled(point(x, y), point(x + w, y + h), color, r * scale);
}

void View::card(float x, float y, float width, float height)
{
    box(x, y + 3, width, height, rgb(0xc8dfef), 13);
    box(x, y, width, height, white, 13);
}

void View::text(float x, float y, float size, ImU32 color, const std::string &str, bool strong,
                float max_width, bool wrap)
{
    auto font = strong ? bold : regular;
    float px = std::round(size * scale * 1.2f);
    auto pos = point(x, y);
    auto draw = ImGui::GetWindowDrawList();
    const char *begin = str.c_str(), *end = begin + str.size();
    if (!wrap && max_width > 0
        && font->CalcTextSizeA(px, FLT_MAX, 0, begin, end).x > max_width * scale) {
        float dots = font->CalcTextSizeA(px, FLT_MAX, 0, "…").x;
        float width = font->CalcTextSizeA(px, max_width * scale - dots, 0, begin, end, &end).x;
        draw->AddText(font, px, pos, color, begin, end);
        draw->AddText(font, px, {pos.x + width, pos.y}, color, "…");
        if (ImGui::IsMouseHoveringRect(pos, point(x + max_width, y + size)))
            ImGui::SetTooltip("%s", str.c_str());
        return;
    }
    draw->AddText(font, px, pos, color, begin, end, wrap ? max_width * scale : 0);
}

bool View::button(const char *key, float x, float y, float width, float height, Tone tone,
                  bool enabled)
{
    ImU32 base = rgb(0xe7f2fd), hover = rgb(0xd5eaff), pressed = rgb(0xc2e2ff), fg = deep;
    if (tone == Tone::primary) {
        base = rgb(0x0873d5);
        hover = rgb(0x1285ea);
        pressed = deep;
        fg = white;
    } else if (tone == Tone::play) {
        base = gold;
        hover = rgb(0xffde61);
        pressed = rgb(0xffb719);
        fg = rgb(0x482f07);
    } else if (tone == Tone::quiet) {
        base = soft;
        hover = rgb(0xe8f2fc);
        fg = muted;
    } else if (tone == Tone::secondary) {
        base = white;
        hover = rgb(0xe7f4ff);
        fg = deep;
    } else if (tone == Tone::danger) {
        base = rgb(0xffe7e4);
        hover = rgb(0xffd5ce);
        pressed = rgb(0xffc1ba);
        fg = rgb(0xb23324);
    }
    if (!enabled) {
        base = rgb(0xe2ebf3);
        fg = rgb(0x536980);
    }
    bool major = tone == Tone::play || tone == Tone::primary;
    if (major && enabled)
        box(x, y + 3, width, height, tone == Tone::play ? rgb(0xda9418) : deep, 7);
    ImGui::PushStyleColor(ImGuiCol_Button, base);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, pressed);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0);
    auto font = tone == Tone::quiet ? regular : bold;
    auto label = tr(key);
    float pixels = std::round((tone == Tone::play ? 19 : major ? 16 : 15) * scale * 1.2f);
    float span = font->CalcTextSizeA(pixels, FLT_MAX, 0, label).x;
    if (span > (width - 12) * scale)
        pixels *= (width - 12) * scale / span;
    ImGui::PushFont(font, pixels);
    ImGui::BeginDisabled(!enabled);
    ImGui::SetCursorScreenPos(point(x, y));
    bool clicked = ImGui::Button(label, {width * scale, height * scale});
    ImGui::EndDisabled();
    ImGui::PopFont();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    return clicked;
}

void View::header(const Layout &l)
{
    auto draw = ImGui::GetWindowDrawList();
    draw->AddRectFilledMultiColor(point(0, 0), point(l.width, l.header), deep, rgb(0x138be6),
                                  rgb(0x148ce5), rgb(0x075fb4));
    for (int row = 0; row < 5; ++row)
        for (int col = 0; col < 22; ++col) {
            auto pos = point(l.width - 550 + col * 16 + (row % 2) * 8, 9 + row * 16);
            draw->AddCircleFilled(pos, (1 + col / 12.f) * scale, rgb(0xffffff, 24));
        }
    box(0, l.header - 4, l.width, 4, gold);
    float size = l.header - 12;
    draw->AddImage(ImTextureID(reinterpret_cast<uintptr_t>(icon)), point(l.margin, 4),
                   point(l.margin + size, size + 4));
    float x = l.margin + size + 14;
    text(x, l.compact ? 5 : 9, l.compact ? 24 : 28, white, tr("title"), true);
    text(x, l.compact ? 37 : 46, 15, rgb(0xe0f3ff), tr(app.payload() ? "download_note" : "welcome"),
         false, l.width - l.margin - x - 350);
    auto who = format("next_profile", {{"name", app.profiles.profiles[app.profiles.active].name}});
    float w = 200;
    x = l.width - l.margin - w;
    if (app.payload()
        && button("tool_cache", x - 142, l.compact ? 26 : 33, 132, l.compact ? 34 : 38,
                  Tone::secondary, !app.busy())) {
        attempt(app, [&] {
            input = utf8(cache_path());
            show(Popup::tools);
        });
    }
    text(x + 2, l.compact ? 3 : 8, 14, white, who, true, w - 4);
    if (button("manage_profiles", x, l.compact ? 26 : 33, w, l.compact ? 34 : 38, Tone::secondary,
               !app.busy())) {
        attempt(app, [&] {
            app.refresh_profiles();
            show(Popup::profiles);
        });
    }
}

void View::form(const Layout &l)
{
    float y = l.main_y, pad = l.compact ? 16 : 20, x = l.margin + pad, w = l.left_w - 2 * pad;
    float step = l.compact ? 42 : 50, h = l.compact ? 33 : 37;
    card(l.margin, y, l.left_w, l.panel_h);
    box(x, y + 17, 5, 19, blue, 2);
    text(x + 14, y + 13, 20, ink, tr("input_locations"), true);
    y += l.compact ? 47 : 53;
    auto &in = app.inputs;
    auto field = [&](const char *key, const char *title, std::string &value, Pick type,
                     bool enabled = true) {
        float label_width = use_chinese() ? 111 : 152;
        float buttons = type == Pick::firmware_zip ? 132 : 91;
        float edit = w - label_width - buttons - 9;
        ImGui::PushID(key);
        text(x, y + (h - 18) / 2 - 1, 15, enabled ? ink : muted, title, true, label_width - 4);
        ImGui::BeginDisabled(!enabled);
        ImGui::SetCursorScreenPos(point(x + label_width, y));
        ImGui::SetNextItemWidth(edit * scale);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                            {9 * scale, (h * scale - ImGui::GetFontSize()) / 2});
        if (ImGui::InputText("##path", &value) && type == Pick::install)
            app.install_changed();
        ImGui::PopStyleVar();
        if (!value.empty() && ImGui::IsItemHovered() && !ImGui::IsItemActive())
            ImGui::SetTooltip("%s", value.c_str());
        if (type == Pick::firmware_zip) {
            if (button("zip", x + w - buttons, y, 52, h))
                browse(type);
            if (button("folder", x + w - 74, y, 74, h))
                browse(Pick::firmware_folder);
        } else if (button("browse", x + w - buttons, y, buttons, h))
            browse(type);
        ImGui::EndDisabled();
        ImGui::PopID();
        y += step;
    };
    ImGui::BeginDisabled(app.busy());
    field("install", tr("installation"), in.install, Pick::install);
    box(x, y, w, 1, border);
    y += l.compact ? 10 : 12;
    float half = (w - 8) / 2;
    if (button("package_mode", x, y, half, h, in.imported ? Tone::quiet : Tone::primary))
        in.imported = false;
    if (button("imported_mode", x + half + 8, y, half, h,
               in.imported ? Tone::primary : Tone::quiet))
        in.imported = true;
    y += step + 5;
    if (in.imported) {
        field("game", tr("imported_game"), in.game, Pick::game);
    } else {
        field("source", tr("base_game"), in.source, Pick::source);
        field("update", tr("update"), in.update, Pick::update);
    }
    field("keys", "prod.keys", in.keys, Pick::keys, in.needs_keys());
    field("firmware", tr("firmware"), in.firmware, Pick::firmware_zip);
    ImGui::EndDisabled();
    text(x, y - 3, 14, muted, tr("firmware_hint"), false, w, true);
}

void View::draw_language(float x, float y, float width, float height)
{
    auto name = [](size_t index) { return index ? languages[index].name : tr("system_default"); };
    ImGui::SetCursorScreenPos(point(x, y));
    ImGui::SetNextItemWidth(width * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        {10 * scale, (height * scale - ImGui::GetFontSize()) / 2});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8 * scale, 8 * scale});
    if (ImGui::BeginCombo("##game-language", name(app.language))) {
        for (size_t i = 0; i < std::size(languages); ++i) {
            if (ImGui::Selectable(name(i), app.language == i))
                attempt(app, [&] { app.set_language(i); });
            if (app.language == i)
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar(2);
}

void View::actions(const Layout &l)
{
    float x = l.width - l.margin - l.right_w, y = l.main_y, pad = l.compact ? 16 : 20;
    float w = l.right_w - 2 * pad;
    card(x, y, l.right_w, l.panel_h);
    x += pad;
    box(x, y + 17, 5, 19, blue, 2);
    text(x + 14, y + 13, 20, ink, tr("game_language"), true);
    draw_language(x, y + (l.compact ? 47 : 53), w, l.compact ? 33 : 37);
    text(x, y + (l.compact ? 85 : 96), 13, muted, tr("next_launch"), false, w, true);
    y += l.compact ? 120 : 137;
    if (button("play", x, y, w, l.compact ? 42 : 49, Tone::play, app.can_play()))
        attempt(app, [&] { app.start(Work::play); });
    y += l.compact ? 51 : 61;
    if (app.cancellable()) {
        if (button(app.preparing() ? "cancel_preparation" : "cancel_operation", x, y, w,
                   l.compact ? 36 : 40, Tone::danger))
            app.cancel();
    } else if (button("prepare", x, y, w, l.compact ? 36 : 40, Tone::primary, !app.busy())) {
        attempt(app, [&] { app.start(Work::prepare); });
    }
    y += l.compact ? 46 : 55;
    box(x, y, w, 1, border);
    y += l.compact ? 10 : 13;
    if (button("rollback", x, y, w, l.compact ? 32 : 35, Tone::normal, app.can_rollback()))
        attempt(app, [&] { app.start(Work::rollback); });
    y += l.compact ? 37 : 42;
    text(x, y, 13, muted, tr("rollback_hint"), false, w, true);
    if (button("diagnostics", x, l.main_y + l.panel_h - (l.compact ? 47 : 56), w,
               l.compact ? 32 : 36, Tone::quiet, !app.busy()))
        browse(Pick::diagnostics);
}

void View::footer(const Layout &l)
{
    float pad = l.compact ? 14 : 18, x = l.margin + pad, y = l.footer_y;
    float w = l.width - 2 * x, height = l.height - l.margin - y;
    card(l.margin, y, l.width - 2 * l.margin, height);
    auto draw = ImGui::GetWindowDrawList();
    ImU32 color = app.busy() ? blue : app.ready ? rgb(0x188756) : rgb(0x788ea4);
    draw->AddCircleFilled(point(x + 6, y + 26), 5 * scale, color);
    text(x + 19, y + 15, 16, ink, tr("activity"), true);
    float bx = x + w;
    for (auto key : {"run_logs", "task_logs", "saves_folder"}) {
        float width = use_chinese() ? 98 : 112;
        bx -= width;
        if (button(key, bx, y + 10, width, 31, Tone::quiet)) {
            attempt(app, [&] {
                if (std::string_view(key) == "task_logs")
                    app.open_log();
                else
                    open_directory(
                        app.user
                        / (std::string_view(key) == "run_logs" ? HOST_LOG_DIR : SAVE_DIRECTORY));
            });
        }
        bx -= 8;
    }
    if (button("copy", bx - 88, y + 10, 88, 31, Tone::quiet, !app.details.empty()))
        SDL_SetClipboardText(app.details.c_str());
    text(x, y + 46, 15, muted, app.status, false, w);
    box(x, y + 71, w, 6, rgb(0xe1edf7), 3);
    if (app.progress > 0)
        box(x, y + 71, std::max(6.f, w * app.progress), 6, blue, 3);
    float log_h = height - 84 - pad;
    ImGui::SetCursorScreenPos(point(x, y + 84));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6 * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {9 * scale, 6 * scale});
    ImGui::PushFont(regular, std::round(17 * scale));
    if (ImGui::BeginChild("##output", {w * scale, log_h * scale},
                          ImGuiChildFlags_AlwaysUseWindowPadding)) {
        if (app.details.empty())
            ImGui::TextDisabled("%s", tr("no_logs"));
        else {
            bool bottom = ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 3;
            ImGui::PushTextWrapPos(0);
            ImGui::TextUnformatted(app.details.c_str(), app.details.c_str() + app.details.size());
            ImGui::PopTextWrapPos();
            if (bottom && last_detail != app.details)
                ImGui::SetScrollHereY(1);
            last_detail = app.details;
        }
    }
    ImGui::EndChild();
    ImGui::PopFont();
    ImGui::PopStyleVar(2);
}

void View::browse(Pick type)
{
    attempt(app, [&] { dialog = choose_file(window, type, app); });
}

void View::receive()
{
    if (!dialog || !dialog->done.load(std::memory_order_acquire))
        return;
    auto result = std::move(dialog);
    if (!result->error.empty()) {
        input = result->initial;
        purpose = result->type;
        show(Popup::manual);
    } else if (!result->path.empty()) {
        attempt(app, [&] { accept(result->type, result->path); });
    }
}

void View::accept(Pick type, std::string path)
{
    if (path.empty() || app.busy())
        return;
    auto &in = app.inputs;
    switch (type) {
    case Pick::downloads:
        app.start(Work::tools, fs::canonical(path_of(path)));
        break;
    case Pick::source:
        in.source = path;
        break;
    case Pick::update:
        in.update = path;
        break;
    case Pick::keys:
        in.keys = path;
        break;
    case Pick::game:
        in.game = path;
        break;
    case Pick::install:
        in.install = path;
        app.install_changed();
        app.refresh_install();
        break;
    case Pick::firmware_zip:
    case Pick::firmware_folder:
        in.firmware = path;
        break;
    case Pick::backup:
    case Pick::import_folder:
    case Pick::import_save:
        input = path;
        show(Popup::restore);
        break;
    case Pick::export_save:
    case Pick::diagnostics: {
        auto file = path_of(path);
        if (file.extension().empty())
            file += ".zip";
        if (fs::exists(file)) {
            input = utf8(file);
            purpose = type;
            show(Popup::overwrite);
        } else
            app.start(type == Pick::export_save ? Work::export_save : Work::diagnostic, file);
        break;
    }
    }
}

void View::show(Popup which)
{
    if (which != Popup::error)
        back = popup == Popup::profiles || popup == Popup::tools ? popup : Popup::none;
    popup = which;
    focus = true;
}

void View::dismiss()
{
    popup = back;
    back = Popup::none;
    focus = false;
}

void View::profiles(float width)
{
    auto &list = app.profiles;
    auto name = [&](size_t i) {
        auto &item = list.profiles[i];
        if (std::string_view(item.id) == NABBIT_DEFAULT_PROFILE)
            return format("default_profile", {{"name", item.name}});
        return std::string(item.name);
    };
    float x = 24, w = width - x * 2, cell = (w - 20) / 3;
    text(x, 19, 22, ink, tr("profiles_title"), true);
    text(x, 58, 16, muted, app.save_note, false, w);
    ImGui::SetCursorScreenPos(point(x, 88));
    ImGui::SetNextItemWidth(w * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10 * scale, 9 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {8 * scale, 8 * scale});
    if (ImGui::BeginCombo("##profile", name(app.selected).c_str())) {
        for (size_t i = 0; i < list.count; ++i) {
            ImGui::PushID(static_cast<int>(i));
            auto pos = ImGui::GetCursorScreenPos();
            if (ImGui::Selectable("##option", i == app.selected, 0, {0, 23 * scale}))
                app.selected = i;
            ImGui::GetWindowDrawList()->AddText(pos, ink, name(i).c_str());
            if (i == app.selected)
                ImGui::SetItemDefaultFocus();
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar(2);
    auto action = [&](int i, const char *key, Tone tone = Tone::normal) {
        return button(key, x + (i % 3) * (cell + 10), 140 + (i / 3) * 50, cell, 39, tone);
    };
    if (action(0, "create_profile")) {
        input.clear();
        show(Popup::create);
    }
    if (action(1, "rename_profile")) {
        input = list.profiles[app.selected].name;
        show(Popup::rename);
    }
    if (action(2, "select_profile", Tone::primary))
        attempt(app, [&] { app.use_profile(); });
    if (action(3, "export_save"))
        browse(Pick::export_save);
    if (action(4, "backup_save"))
        attempt(app, [&] { app.start(Work::backup); });
    if (action(5, "restore_save"))
        browse(Pick::backup);
    if (action(6, "import_save"))
        browse(Pick::import_save);
    if (action(7, "import_folder"))
        browse(Pick::import_folder);
    if (action(8, "clean_saves", Tone::danger))
        show(Popup::prune);
    if (action(9, "open_saves"))
        attempt(app, [&] { open_directory(app.saves().folder()); });
    if (action(10, "open_backups"))
        attempt(app, [&] { open_directory(app.saves().backups()); });
    if (action(11, "close", Tone::primary))
        dismiss();
    text(x, 349, 15, muted, tr("profile_help"), false, w, true);
}

void View::tools(float width)
{
    auto payload = app.payload();
    uint64_t bytes = 0;
    for (auto &item : payload->manifest().at("downloads"))
        bytes += item.at("size").get<uint64_t>();
    text(24, 18, 21, ink, tr("tool_cache"), true);
    text(24, 61, 16, muted, format("cache_help", {{"size", number((bytes + mib - 1) / mib)}}),
         false, width - 48, true);
    text(24, 150, 15, ink, input, false, width - 48);
    auto action = [&](int i, const char *key, Tone tone = Tone::normal) {
        auto cell = (width - 68) / 3;
        return button(key, 24 + (i % 3) * (cell + 10), 193 + (i / 3) * 51, cell, 40, tone);
    };
    if (action(0, "cache_prepare", Tone::primary)) {
        dismiss();
        attempt(app, [&] { app.start(Work::tools); });
    }
    if (action(1, "cache_import")) {
        dismiss();
        browse(Pick::downloads);
    }
    if (action(2, "cache_verify")) {
        dismiss();
        attempt(app, [&] { app.start(Work::verify_tools); });
    }
    if (action(3, "cache_folder"))
        attempt(app, [&] { open_directory(cache_path()); });
    if (action(4, "cache_clear", Tone::danger))
        show(Popup::clear_tools);
    if (action(5, "licenses"))
        show(Popup::licenses);
    if (button("close", width - 154, 315, 130, 36, Tone::quiet))
        dismiss();
}

void View::modal(const Layout &layout)
{
    if (popup == Popup::none)
        return;
    const char *id = "##modal";
    if (!ImGui::IsPopupOpen(id))
        ImGui::OpenPopup(id);
    bool profile = popup == Popup::profiles;
    bool entry = popup == Popup::create || popup == Popup::rename || popup == Popup::manual;
    bool notices = popup == Popup::licenses;
    float w = profile || notices || popup == Popup::tools ? 682 : 572;
    float h = profile || notices ? 462 : popup == Popup::tools ? 374 : entry ? 204 : 250;
    origin = point((layout.width - w) / 2, (layout.height - h) / 2);
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize({w * scale, h * scale});
    if (!ImGui::BeginPopupModal(id, nullptr, fixed))
        return;
    origin = ImGui::GetWindowPos();
    bool escape = ImGui::IsKeyPressed(ImGuiKey_Escape);
    ImGui::BeginDisabled(app.busy() || choosing());
    if (popup == Popup::tools) {
        tools(w);
        if (escape && !app.busy() && !choosing())
            dismiss();
    } else if (profile) {
        profiles(w);
        if (escape && !app.busy() && !choosing())
            dismiss();
    } else {
        const char *title = "profile_name";
        std::string prompt;
        switch (popup) {
        case Popup::licenses:
            title = "license_heading";
            prompt = app.payload()->licenses();
            break;
        case Popup::clear_tools:
            title = "cache_clear";
            prompt = tr("cache_confirm");
            break;
        case Popup::manual:
            title = "path";
            prompt = tr("manual_hint");
            break;
        case Popup::prune:
            title = "clean_title";
            prompt = tr("clean_confirm");
            break;
        case Popup::restore:
            title = "import_title";
            prompt = format("import_confirm", {{"name", app.profiles.profiles[app.selected].name}})
                     + "\n" + input;
            break;
        case Popup::overwrite:
            title = "replace_action";
            prompt = std::string(tr("replace")) + "\n" + input;
            break;
        case Popup::error:
            title = "title";
            prompt = app.error;
            break;
        default:
            prompt = tr("enter_name");
            break;
        }
        text(24, 18, 21, ink, tr(title), true);
        bool confirmed = false;
        if (entry) {
            text(24, 58, 15, muted, prompt, false, w - 48);
            ImGui::SetCursorScreenPos(point(24, 87));
            ImGui::SetNextItemWidth((w - 48) * scale);
            if (focus)
                ImGui::SetKeyboardFocusHere();
            focus = false;
            ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {10 * scale, 9 * scale});
            confirmed = ImGui::InputText("##entry", &input,
                                         ImGuiInputTextFlags_EnterReturnsTrue
                                             | ImGuiInputTextFlags_AutoSelectAll);
            ImGui::PopStyleVar();
        } else {
            ImGui::SetCursorScreenPos(point(24, 58));
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {10 * scale, 10 * scale});
            if (ImGui::BeginChild("##prompt", {(w - 48) * scale, (h - 130) * scale},
                                  ImGuiChildFlags_AlwaysUseWindowPadding)) {
                ImGui::PushTextWrapPos(0);
                ImGui::TextUnformatted(prompt.c_str());
                ImGui::PopTextWrapPos();
            }
            ImGui::EndChild();
            ImGui::PopStyleVar();
        }
        bool cancel = escape && !app.busy() && !choosing();
        if (notices && button("copy_licenses", w - 280, h - 57, 118, 36, Tone::quiet))
            SDL_SetClipboardText(prompt.c_str());
        if (popup == Popup::error && button("copy", w - 280, h - 57, 118, 36, Tone::quiet))
            SDL_SetClipboardText(app.details.c_str());
        if (!notices && popup != Popup::error
            && button("cancel", w - 280, h - 57, 118, 36, Tone::quiet))
            cancel = true;
        if (button("ok", w - 150, h - 57, 126, 36, Tone::primary))
            confirmed = true;
        if (cancel || confirmed) {
            auto which = popup;
            dismiss();
            if (which == Popup::error)
                app.error.clear();
            else if (!cancel)
                attempt(app, [&] {
                    switch (which) {
                    case Popup::clear_tools:
                        dismiss();
                        app.start(Work::clear_tools);
                        break;
                    case Popup::manual:
                        accept(purpose, input);
                        break;
                    case Popup::create:
                    case Popup::rename:
                        app.edit_profile(input, which == Popup::rename);
                        break;
                    case Popup::prune:
                        app.start(Work::prune);
                        break;
                    case Popup::restore:
                        app.start(Work::restore, path_of(input));
                        break;
                    case Popup::overwrite:
                        app.start(purpose == Pick::diagnostics ? Work::diagnostic
                                                               : Work::export_save,
                                  path_of(input));
                        break;
                    default:
                        break;
                    }
                });
        }
    }
    ImGui::EndDisabled();
    if (popup == Popup::none)
        ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
}

void View::draw(const Layout &layout)
{
    receive();
    scale = layout.scale;
    origin = {};
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushFont(regular, std::round(19 * scale));
    ImGui::Begin("##launcher", nullptr, fixed | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    box(0, 0, layout.width, layout.height, sky);
    ImGui::BeginDisabled(choosing() || popup != Popup::none);
    header(layout);
    form(layout);
    actions(layout);
    footer(layout);
    ImGui::EndDisabled();
    if (!app.error.empty() && popup != Popup::error) {
        back = popup == Popup::profiles ? Popup::profiles : Popup::none;
        show(Popup::error);
    }
    modal(layout);
    ImGui::End();
    ImGui::PopFont();
}

} // namespace launcher
