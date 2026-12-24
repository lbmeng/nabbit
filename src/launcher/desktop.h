#pragma once

#include "view.h"

namespace launcher {

class Desktop {
public:
    explicit Desktop(Controller &app);
    ~Desktop();
    Desktop(const Desktop &) = delete;
    Desktop &operator=(const Desktop &) = delete;

    void frame();
    void poll(int wait_ms);
    SDL_Window *window() const
    {
        return handle;
    }
    View &view() const
    {
        return *ui;
    }
    Layout layout() const;

private:
    Controller &app;
    SDL_Window *handle = nullptr;
    SDL_Renderer *renderer = nullptr;
    SDL_Texture *icon = nullptr;
    std::unique_ptr<View> ui;
    bool core = false, platform = false, graphics = false;
    void shutdown();
    void process(const SDL_Event &event);
};

} // namespace launcher
