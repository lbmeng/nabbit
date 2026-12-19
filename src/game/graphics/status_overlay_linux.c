#include "status_overlay.h"
#include <pango/pangocairo.h>

typedef struct {
    SDL_Window *window;
    SDL_Surface *pixels;
    cairo_surface_t *image;
    cairo_t *cr;
    PangoLayout *layout;
} Canvas;

static bool begin(Canvas *canvas, SDL_Window *window)
{
    SDL_Surface *pixels = SDL_GetWindowSurface(window);
    int w, h;
    if (!pixels || !SDL_GetWindowSize(window, &w, &h) || !w || !h)
        return false;
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_RGB24, pixels->w, pixels->h);
    if (cairo_surface_status(image) != CAIRO_STATUS_SUCCESS) {
        cairo_surface_destroy(image);
        return false;
    }
    cairo_t *cr = cairo_create(image);
    cairo_scale(cr, (double)pixels->w / w, (double)pixels->h / h);
    *canvas = (Canvas){window, pixels, image, cr, pango_cairo_create_layout(cr)};
    return true;
}

static void present(Canvas *canvas)
{
    SDL_Surface *pixels = canvas->pixels;
    cairo_surface_flush(canvas->image);
    if (SDL_LockSurface(pixels)) {
        bool ok = SDL_ConvertPixels(pixels->w, pixels->h, SDL_PIXELFORMAT_XRGB8888,
                                    cairo_image_surface_get_data(canvas->image),
                                    cairo_image_surface_get_stride(canvas->image), pixels->format,
                                    pixels->pixels, pixels->pitch);
        SDL_UnlockSurface(pixels);
        if (ok)
            SDL_UpdateWindowSurface(canvas->window);
    }
    g_object_unref(canvas->layout);
    cairo_destroy(canvas->cr);
    cairo_surface_destroy(canvas->image);
}

static void color(Canvas *canvas, unsigned rgb)
{
    cairo_set_source_rgb(canvas->cr, (rgb >> 16) / 255., ((rgb >> 8) & 255) / 255.,
                         (rgb & 255) / 255.);
}

static void rect(Canvas *c, double x, double y, double w, double h, unsigned rgb)
{
    color(c, rgb);
    cairo_rectangle(c->cr, x, y, w, h);
    cairo_fill(c->cr);
}

static void label(Canvas *c, const char *text, int x, int y, int w, int size, unsigned rgb,
                  bool bold)
{
    PangoFontDescription *font = pango_font_description_from_string("Sans");
    pango_font_description_set_absolute_size(font, size * PANGO_SCALE);
    if (bold)
        pango_font_description_set_weight(font, PANGO_WEIGHT_BOLD);
    pango_layout_set_font_description(c->layout, font);
    pango_font_description_free(font);
    pango_layout_set_width(c->layout, w * PANGO_SCALE);
    pango_layout_set_ellipsize(c->layout, PANGO_ELLIPSIZE_END);
    pango_layout_set_text(c->layout, text ? text : "", -1);
    color(c, rgb);
    cairo_move_to(c->cr, x, y);
    pango_cairo_show_layout(c->cr, c->layout);
}

static SDL_Window *game, *status;
enum { STATUS_HEIGHT = 34, STATUS_PADDING = 12 };

void status_overlay_init(SDL_Window *window)
{
    game = window;
}

void status_overlay_show(const char *text)
{
    if (!text) {
        if (status && !(SDL_GetWindowFlags(status) & SDL_WINDOW_HIDDEN))
            SDL_HideWindow(status);
        return;
    }
    if (!status)
        status =
            SDL_CreatePopupWindow(game, STATUS_INSET, STATUS_INSET, STATUS_WIDTH, STATUS_HEIGHT,
                                  SDL_WINDOW_TOOLTIP | SDL_WINDOW_HIGH_PIXEL_DENSITY);
    if (!status)
        return;
    if (SDL_GetWindowFlags(status) & SDL_WINDOW_HIDDEN)
        SDL_ShowWindow(status);
    Canvas c;
    if (!begin(&c, status))
        return;
    rect(&c, 0, 0, STATUS_WIDTH, STATUS_HEIGHT, 0x102332);
    label(&c, text, STATUS_PADDING, 5, STATUS_WIDTH - 2 * STATUS_PADDING, STATUS_FONT_SIZE,
          0xffffff, true);
    present(&c);
}

void status_overlay_quit(void)
{
    if (status)
        SDL_DestroyWindow(status);
    status = NULL;
    game = NULL;
}
