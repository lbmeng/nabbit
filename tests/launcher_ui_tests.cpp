#include "desktop.h"
#include "application_id.h"
#include "launcher_release.h"

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include <cmath>
#include <thread>

using namespace launcher;

static void draw(Desktop &desktop, float x, float y, bool down)
{
    auto &io = ImGui::GetIO();
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    io.AddFocusEvent(true);
    io.AddMousePosEvent(x, y);
    io.AddMouseButtonEvent(0, down);
    ImGui::NewFrame();
    desktop.view().draw(desktop.layout());
    ImGui::Render();
}

static void click(Desktop &desktop, float x, float y)
{
    float scale = desktop.layout().scale;
    for (bool pressed : {false, true, false})
        draw(desktop, x * scale, y * scale, pressed);
}

static void check_glyphs(const char *text)
{
    auto font = ImGui::GetIO().FontDefault;
    while (*text) {
        auto code = SDL_StepUTF8(&text, nullptr);
        if (code > 32)
            CHECK(font->IsGlyphInFont(code));
    }
}

int main(int argc, char **argv)
try {
    bool chinese = argc >= 2 && std::string_view(argv[1]) == "zh-Hant";
    bool single = argc == 3 && std::string_view(argv[2]) == "--single";
    set_display_locale(chinese ? "zh-Hant" : "en-US");
    ReleaseFixture f;
    auto payload = single ? Payload::open("launcher.bin") : nullptr;
    CHECK(!single || payload);
    Controller app(f.root, payload);
    std::string tag = chinese ? "nightly-20260101-abcdef012345" : "v1.2.3";
    if (single)
        tag = payload->manifest().value("release", "");
    else {
        CHECK(app.release_tag().empty());
        write_json(f.root / "bundle.json", {{"schema", 1},
                                            {"version", "abcdef012345"},
                                            {"release", tag},
                                            {"paths", Bundle::paths()},
                                            {"files", {{"test", Json::object()}}}});
    }
    Desktop desktop(app);
    const char *id = SDL_GetHint(SDL_HINT_APP_ID);
    CHECK(id && std::string_view(id) == NABBIT_APP_ID);
    // The hint takes precedence over metadata, so also check the stored identifier
    CHECK(std::string_view(SDL_GetStringProperty(SDL_GetGlobalProperties(),
                                                 SDL_PROP_APP_METADATA_IDENTIFIER_STRING, ""))
          == NABBIT_APP_ID);
    ImGui::GetIO().ConfigInputTrickleEventQueue = false;
    std::string title = chinese ? "Nabbit 启动器" : "Nabbit Launcher";
    if (!tag.empty())
        title += " - " + tag;
    CHECK(std::string(SDL_GetWindowTitle(desktop.window())) == title);
    CHECK(std::string(tr("play")) == (chinese ? "开始游戏" : "Start Game"));
    CHECK(std::string(tr("profiles_title")) == (chinese ? "档案与存档" : "Profiles and Saves"));
    CHECK(label("stage", "check-toolchain")
          == (chinese ? "校验编译工具链" : "Checking the toolchain"));
    CHECK(label("stage", "verify-source") == (chinese ? "复核编译输入" : "Verifying source files"));
    Selection keys(Pick::keys, app), folder(Pick::install, app), save(Pick::export_save, app);
    CHECK(std::string(tr(keys.title)) == (chinese ? "选择文件" : "Open File"));
    CHECK(std::string(keys.filters[0].name) == (chinese ? "Switch 密钥" : "Switch keys"));
    CHECK(std::string(keys.filters[0].pattern) == "keys");
    CHECK(folder.mode == SDL_FILEDIALOG_OPENFOLDER
          && std::string(tr(folder.title)) == (chinese ? "选择目录" : "Choose Folder"));
    CHECK(save.mode == SDL_FILEDIALOG_SAVEFILE
          && std::string(tr(save.title)) == (chinese ? "导出存档" : "Export Save"));
    CHECK(Selection(Pick::firmware_folder, app).mode == SDL_FILEDIALOG_OPENFOLDER);
    CHECK(std::string(Selection(Pick::firmware_zip, app).filters[0].pattern) == "zip");
    for (auto &item : catalog()) {
        check_glyphs(item.english);
        check_glyphs(item.chinese);
    }
    for (auto &lang : languages)
        if (lang.name)
            check_glyphs(lang.name);
    for (auto size : {ImVec2{820, 620}, ImVec2{920, 640}, ImVec2{1060, 744}}) {
        CHECK(SDL_SetWindowSize(desktop.window(), int(size.x), int(size.y)));
        SDL_SyncWindow(desktop.window());
        desktop.poll(0);
        desktop.frame();
        auto layout = desktop.layout();
        CHECK(layout.footer_y + 120 < layout.height);
        CHECK(layout.left_w > 480 && layout.right_w >= 262);
        CHECK(ImGui::GetDrawData()->TotalVtxCount > 500);
    }
    Layout scaled(2, 1640, 1240);
    CHECK(scaled.scale == 2 && scaled.compact && scaled.width == 820);
    auto l = desktop.layout();
    // Exercise Copy log only with SDL's private clipboard
    if (std::string_view(SDL_GetCurrentVideoDriver()) == "dummy") {
        app.event({{"type", "stage"}, {"stage", "build-sdk"}, {"status", "running"}});
        app.event({{"type", "output"}, {"text", "ninja: error: build stopped\n"}});
        app.report(format("failed_command", {{"code", "1"}}));
        desktop.frame();
        CHECK(app.error.find(chinese ? "编译图形开发包失败" : "graphics SDK") != std::string::npos);
        click(desktop, l.width / 2 + 65, l.height / 2 + 86);
        auto clipboard = SDL_GetClipboardText();
        CHECK(clipboard && app.details == clipboard);
        SDL_free(clipboard);
        CHECK(!app.error.empty());
        click(desktop, l.width / 2 + 199, l.height / 2 + 86);
        CHECK(app.error.empty());
    }
    if (single) {
        CHECK(Selection(Pick::downloads, app).mode == SDL_FILEDIALOG_OPENFOLDER);
        CHECK(std::string_view(tr("copy_licenses")) == (chinese ? "复制许可证" : "Copy licenses"));
        CHECK(std::string_view(tr("copy")) == (chinese ? "复制日志" : "Copy log"));
        click(desktop, l.width - l.margin - 268, 45);
        desktop.frame();
        CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
        click(desktop, l.width / 2 + 214, l.height / 2 + 75);
        desktop.frame();
        CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
        click(desktop, l.width / 2 + 251, l.height / 2 + 189);
        desktop.frame();
        click(desktop, l.width / 2 + 251, l.height / 2 + 145);
        desktop.frame();
        CHECK(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
    }
    float row = l.main_y + (l.compact ? 47 + 43 + 10 : 53 + 51 + 12) + 16;
    click(desktop, l.margin + l.left_w * .75f, row);
    CHECK(app.inputs.imported && !app.inputs.needs_keys());
    desktop.view().accept(Pick::firmware_folder, "固件 目录");
    CHECK(app.inputs.needs_keys() && app.inputs.firmware == "固件 目录");
    click(desktop, l.margin + l.left_w * .25f, row);
    CHECK(!app.inputs.imported);
    desktop.view().accept(Pick::source, "本体.nsp");
    desktop.view().accept(Pick::update, "更新.xci");
    desktop.view().accept(Pick::keys, "prod.keys");
    desktop.view().accept(Pick::firmware_zip, "固件.zip");
    CHECK(app.inputs.source == "本体.nsp" && app.inputs.update == "更新.xci"
          && app.inputs.keys == "prod.keys");
    write_json(f.current, f.publish("game"));
    desktop.view().accept(Pick::install, utf8(f.workspace));
    CHECK(app.can_play());
    app.set_language(chinese ? 3 : 2);
    CHECK(setting("game.language") == (chinese ? "en-US" : "zh-Hant"));
    CHECK(std::string(SDL_GetWindowTitle(desktop.window())) == title);
    desktop.view().accept(Pick::install, utf8(f.root));
    CHECK(!app.can_play());
    click(desktop, l.width - l.margin - 95, 45);
    desktop.frame();
    CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
    click(desktop, l.width / 2 - 210, l.height / 2 - 70);
    desktop.frame();
    for (int i = 0; i < 6 && !ImGui::GetIO().WantTextInput; ++i)
        desktop.frame();
    CHECK(ImGui::GetIO().WantTextInput);
    SDL_Event text{};
    text.type = SDL_EVENT_TEXT_INPUT;
    text.text.windowID = SDL_GetWindowID(desktop.window());
    text.text.text = "中文名";
    CHECK(SDL_PushEvent(&text));
    desktop.poll(0);
    // Another window can take focus while polling the desktop. Give
    // synthetic keyboard input the same focus as synthetic clicks.
    ImGui::GetIO().AddFocusEvent(true);
    desktop.frame();
    click(desktop, l.width / 2 + 190, l.height / 2 + 63);
    desktop.frame();
    CHECK(app.profiles.count == 2
          && std::string(app.profiles.profiles[app.selected].name) == "中文名");
    click(desktop, l.width / 2 + 210, l.height / 2 + 78);
    desktop.frame();
    CHECK(!ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
    SDL_Event quit{};
    quit.type = SDL_EVENT_QUIT;
    CHECK(SDL_PushEvent(&quit));
    desktop.poll(0);
    CHECK(app.done());
    std::cout << "Native launcher controls, fonts, Unicode input, dialog and resize passed\n";
} catch (const std::exception &error) {
    std::cerr << error.what() << '\n';
    return 1;
}
