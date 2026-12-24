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

int main()
try {
    ReleaseFixture f;
    Controller app(f.root);
    Desktop desktop(app);
    const char *id = SDL_GetHint(SDL_HINT_APP_ID);
    CHECK(id && std::string_view(id) == NABBIT_APP_ID);
    // The hint takes precedence over metadata, so also check the stored identifier
    CHECK(std::string_view(SDL_GetStringProperty(SDL_GetGlobalProperties(),
                                                 SDL_PROP_APP_METADATA_IDENTIFIER_STRING, ""))
          == NABBIT_APP_ID);
    ImGui::GetIO().ConfigInputTrickleEventQueue = false;
    CHECK(std::string(SDL_GetWindowTitle(desktop.window())) == tr("title"));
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
