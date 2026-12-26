#pragma once

#include "dialogs.h"

#include "imgui.h"

namespace launcher {

struct Layout {
    float scale, width, height, margin, header, main_y, panel_h, right_w, left_w, footer_y;
    bool compact;

    Layout(float scale, float width, float height);
};

class View {
public:
    View(Controller &app, SDL_Window *window, SDL_Texture *icon);
    void draw(const Layout &layout);
    void accept(Pick type, std::string path);
    bool choosing() const
    {
        return bool(dialog);
    }

private:
    Controller &app;
    SDL_Window *window;
    SDL_Texture *icon;
    ImFont *regular, *bold;
    float scale = 1;
    ImVec2 origin{};
    std::shared_ptr<Selection> dialog;
    enum class Popup {
        none,
        profiles,
        create,
        rename,
        restore,
        prune,
        overwrite,
        manual,
        error,
        tools,
        licenses,
        clear_tools
    };
    Popup popup = Popup::none;
    Popup back = Popup::none;
    bool focus = false;
    Pick purpose{};
    std::string input;
    std::string last_detail;
    void browse(Pick type);
    void receive();
    void show(Popup which);
    void dismiss();
    void modal(const Layout &layout);
    void profiles(float width);
    void tools(float width);
    void form(const Layout &layout);
    void actions(const Layout &layout);
    void header(const Layout &layout);
    void footer(const Layout &layout);
    ImVec2 point(float x, float y) const;
    void box(float x, float y, float w, float h, ImU32 color, float r = 0);
    void card(float x, float y, float width, float height);
    void text(float x, float y, float size, ImU32 color, const std::string &str,
              bool strong = false, float max_width = 0, bool wrap = false);
    enum class Tone { normal, primary, play, quiet, secondary, danger };
    bool button(const char *key, float x, float y, float width, float height,
                Tone tone = Tone::normal, bool enabled = true);
    void draw_language(float x, float y, float width, float height);
};

} // namespace launcher
