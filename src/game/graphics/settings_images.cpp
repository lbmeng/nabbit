#include "settings_art.h"

#include <SDL3/SDL.h>

namespace nabbit {
namespace {
#include "settings_images.inc"

struct Artwork {
    const char *png;
    size_t size;
    ImFontAtlasRectId id = ImFontAtlasRectId_Invalid;
    bool tried = false;
};

Artwork images[] = {
    {game_settings_bg, sizeof game_settings_bg - 1},
    {xbox_360, sizeof xbox_360 - 1},
    {xbox_one, sizeof xbox_one - 1},
};

void load(Artwork &art, bool banner)
{
    art.tried = true;
    if (!art.size)
        return;
    SDL_Surface *source = SDL_LoadPNG_IO(SDL_IOFromConstMem(art.png, art.size), true);
    if (!source)
        return;
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    if ((!banner || (source->w == 1280 && source->h == 140))
        && atlas->TexDesiredFormat == ImTextureFormat_RGBA32) {
        ImFontAtlasRect rect;
        art.id = atlas->AddCustomRect(source->w, source->h, &rect);
        if (art.id != ImFontAtlasRectId_Invalid) {
            ImTextureData *tex = atlas->TexData;
            if (SDL_ConvertPixels(source->w, source->h, source->format, source->pixels,
                                  source->pitch, SDL_PIXELFORMAT_RGBA32,
                                  tex->GetPixelsAt(rect.x, rect.y), tex->GetPitch())) {
                atlas->TexPixelsUseColors = true;
            } else {
                atlas->RemoveCustomRect(art.id);
                art.id = ImFontAtlasRectId_Invalid;
            }
        }
    }
    SDL_DestroySurface(source);
}
} // namespace

void reset_pictures()
{
    for (auto &art : images) {
        art.id = ImFontAtlasRectId_Invalid;
        art.tried = false;
    }
}

bool Canvas::picture(Picture image, float x, float y, float w, float h, float r,
                     ImDrawFlags flags) const
{
    Artwork &art = images[static_cast<int>(image)];
    if (!art.tried)
        load(art, image == Picture::SettingsBackground);
    if (art.id == ImFontAtlasRectId_Invalid)
        return false;

    // A font atlas rebuild can change both the coordinates and the texture handle
    ImFontAtlas *atlas = ImGui::GetIO().Fonts;
    ImFontAtlasRect rect;
    if (!atlas->GetCustomRect(art.id, &rect))
        return false;
    ImVec2 uv0 = rect.uv0, uv1 = rect.uv1;
    float crop = std::max(0.f, (rect.h - rect.w * h / w) * .5f);
    uv0.x += .5f / atlas->TexData->Width;
    uv1.x -= .5f / atlas->TexData->Width;
    uv0.y += (crop + .5f) / atlas->TexData->Height;
    uv1.y -= (crop + .5f) / atlas->TexData->Height;
    draw->AddImageRounded(atlas->TexRef, point(x, y), point(x + w, y + h), uv0, uv1, white,
                          r * scale, flags);
    return true;
}

} // namespace nabbit
