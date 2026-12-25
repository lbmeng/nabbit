#define SDL_MAIN_HANDLED
#include "desktop.h"
#include "application_id.h"
#include <SDL3/SDL_main.h>

#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

#include <algorithm>
#include <cmath>
#ifndef _WIN32
extern "C" {
#include "application_icon.h"
}
#endif

namespace launcher {
namespace {

void require(bool ok)
{
    if (!ok)
        throw std::runtime_error(SDL_GetError());
}

#ifdef _WIN32
// Use the same PNG frame as Explorer, without a second copy in the executable
BOOL CALLBACK find_icon(HMODULE module, LPCWSTR type, LPWSTR name, LONG_PTR value)
{
    auto resource = FindResourceW(module, name, type);
    if (!resource)
        return TRUE;
    DWORD length = SizeofResource(module, resource);
    auto bytes = static_cast<const unsigned char *>(LockResource(LoadResource(module, resource)));
    if (!bytes || length < 24 || bytes[0] != 0x89)
        return TRUE;
    auto image = SDL_LoadPNG_IO(SDL_IOFromConstMem(bytes, length), true);
    if (!image)
        return TRUE;
    if (image->w == 256 && image->h == 256) {
        *reinterpret_cast<SDL_Surface **>(value) = image;
        return FALSE;
    }
    SDL_DestroySurface(image);
    return TRUE;
}
#endif

SDL_Surface *load_icon()
{
#ifdef _WIN32
    SDL_Surface *image = nullptr;
    EnumResourceNamesW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(3), find_icon,
                       reinterpret_cast<LONG_PTR>(&image));
    return image;
#else
    return SDL_LoadPNG_IO(SDL_IOFromConstMem(nabbit_icon_png, nabbit_icon_size), true);
#endif
}

} // namespace

Desktop::Desktop(Controller &model) : app(model)
{
    SDL_SetMainReady();
    SDL_SetAppMetadata("Nabbit", nullptr, NABBIT_APP_ID);
    SDL_SetHint(SDL_HINT_APP_ID, NABBIT_APP_ID);
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "none");
#ifdef _WIN32
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "direct3d11,direct3d,opengl,software",
                            SDL_HINT_DEFAULT);
#else
    SDL_SetHintWithPriority(SDL_HINT_RENDER_DRIVER, "opengl,opengles2,software", SDL_HINT_DEFAULT);
#endif
    require(SDL_Init(SDL_INIT_VIDEO));
    try {
        auto display = SDL_GetPrimaryDisplay();
        float dpi = std::max(1.f, SDL_GetDisplayContentScale(display));
        SDL_Rect bounds{0, 0, 1280, 800};
        SDL_GetDisplayUsableBounds(display, &bounds);
        int width = std::min(int(1040 * dpi), std::max(640, bounds.w - 56));
        int height = std::min(int(744 * dpi), std::max(480, bounds.h - 72));
        std::string title = tr("title");
        if (auto tag = app.release_tag(); !tag.empty())
            title += " - " + tag;
        handle = SDL_CreateWindow(title.c_str(), width, height,
                                  SDL_WINDOW_HIDDEN | SDL_WINDOW_RESIZABLE
                                      | SDL_WINDOW_HIGH_PIXEL_DENSITY);
        require(handle != nullptr);
        SDL_SetWindowMinimumSize(handle, std::min(width, int(820 * dpi)),
                                 std::min(height, int(620 * dpi)));
        // The launcher must still open when Vulkan is missing or misconfigured
        renderer = SDL_CreateRenderer(handle, nullptr);
        if (!renderer)
            renderer = SDL_CreateRenderer(handle, "software");
        require(renderer != nullptr);
        auto image = load_icon();
        if (!image)
            fail("bundle_error");
#ifndef _WIN32
        SDL_SetWindowIcon(handle, image);
#endif
        icon = SDL_CreateTextureFromSurface(renderer, image);
        SDL_DestroySurface(image);
        require(icon != nullptr);
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        core = true;
        platform = ImGui_ImplSDL3_InitForSDLRenderer(handle, renderer);
        require(platform);
        graphics = ImGui_ImplSDLRenderer3_Init(renderer);
        require(graphics);
        ui = std::make_unique<View>(app, handle, icon);
        require(SDL_ShowWindow(handle));
    } catch (...) {
        shutdown();
        throw;
    }
}

void Desktop::shutdown()
{
    ui.reset();
    if (graphics)
        ImGui_ImplSDLRenderer3_Shutdown();
    if (platform)
        ImGui_ImplSDL3_Shutdown();
    if (core)
        ImGui::DestroyContext();
    if (icon)
        SDL_DestroyTexture(icon);
    if (renderer)
        SDL_DestroyRenderer(renderer);
    if (handle)
        SDL_DestroyWindow(handle);
    SDL_Quit();
}

Desktop::~Desktop()
{
    shutdown();
}

void Desktop::process(const SDL_Event &event)
{
    ImGui_ImplSDL3_ProcessEvent(&event);
    if (event.type == SDL_EVENT_QUIT
        || (event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED
            && event.window.windowID == SDL_GetWindowID(handle)))
        app.close();
}

void Desktop::poll(int wait_ms)
{
    SDL_Event event;
    if (wait_ms && SDL_WaitEventTimeout(&event, wait_ms))
        process(event);
    while (SDL_PollEvent(&event))
        process(event);
    app.tick();
}

Layout Desktop::layout() const
{
    int w, h;
    require(SDL_GetWindowSize(handle, &w, &h));
    float density = SDL_GetWindowPixelDensity(handle);
    float scale = SDL_GetWindowDisplayScale(handle) / std::max(1.f, density);
    return Layout(std::max(1.f, scale), std::max(1, w), std::max(1, h));
}

void Desktop::frame()
{
    if (SDL_GetWindowFlags(handle) & SDL_WINDOW_MINIMIZED)
        return;
    ImGui_ImplSDLRenderer3_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
    ui->draw(layout());
    ImGui::Render();
    auto scale = ImGui::GetIO().DisplayFramebufferScale;
    require(SDL_SetRenderScale(renderer, scale.x, scale.y));
    SDL_SetRenderDrawColor(renderer, 233, 243, 253, 255);
    SDL_RenderClear(renderer);
    ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), renderer);
    SDL_RenderPresent(renderer);
}

} // namespace launcher
