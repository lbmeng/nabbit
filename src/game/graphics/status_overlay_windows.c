#include <windows.h>
#include <wchar.h>

#include "status_overlay.h"

static HWND owner, overlay;
static HFONT font;
static wchar_t label[STATUS_TEXT_CAP];
static UINT dpi = 96;
enum { STATUS_HEIGHT = 30 };

static void update_font(void)
{
    typedef UINT(WINAPI * GetDpi)(HWND);
    GetDpi get_dpi = (GetDpi)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
    UINT next = get_dpi ? get_dpi(owner) : 96;
    if (!next)
        next = 96;
    if (font && next == dpi)
        return;
    if (font)
        DeleteObject(font);
    dpi = next;
    font = CreateFontW(-MulDiv(STATUS_FONT_SIZE, dpi, 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                       DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY,
                       DEFAULT_PITCH, L"Segoe UI");
}

static LRESULT CALLBACK status_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp)
{
    if (message == WM_PAINT) {
        PAINTSTRUCT paint;
        HDC dc = BeginPaint(hwnd, &paint);
        RECT bounds;
        GetClientRect(hwnd, &bounds);
        FillRect(dc, &bounds, GetStockObject(BLACK_BRUSH));
        HGDIOBJ old = SelectObject(dc, font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        DrawTextW(dc, label, -1, &bounds, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        SelectObject(dc, old);
        EndPaint(hwnd, &paint);
        return 0;
    }
    if (message == WM_NCHITTEST)
        return HTTRANSPARENT;
    return DefWindowProcW(hwnd, message, wp, lp);
}

void status_overlay_init(SDL_Window *window)
{
    owner = SDL_GetPointerProperty(SDL_GetWindowProperties(window),
                                   SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
    WNDCLASSW type = {.lpfnWndProc = status_proc,
                      .hInstance = GetModuleHandleW(NULL),
                      .lpszClassName = L"NabbitStatus"};
    if (!RegisterClassW(&type) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return;
    overlay = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, type.lpszClassName,
        L"", WS_POPUP, 0, 0, STATUS_WIDTH, STATUS_HEIGHT, owner, NULL, type.hInstance, NULL);
    update_font();
    if (overlay)
        SetLayeredWindowAttributes(overlay, 0, 210, LWA_ALPHA);
}

void status_overlay_show(const char *text)
{
    if (!overlay)
        return;
    if (!text) {
        ShowWindow(overlay, SW_HIDE);
        return;
    }
    wchar_t next[STATUS_TEXT_CAP];
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text, -1, next, STATUS_TEXT_CAP))
        return;
    if (wcscmp(label, next)) {
        wcscpy(label, next);
        InvalidateRect(overlay, NULL, FALSE);
    }
    update_font();
    POINT origin = {MulDiv(STATUS_INSET, dpi, 96), MulDiv(STATUS_INSET, dpi, 96)};
    ClientToScreen(owner, &origin);
    SetWindowPos(overlay, HWND_TOP, origin.x, origin.y, MulDiv(STATUS_WIDTH, dpi, 96),
                 MulDiv(STATUS_HEIGHT, dpi, 96), SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void status_overlay_quit(void)
{
    if (overlay)
        DestroyWindow(overlay);
    if (font)
        DeleteObject(font);
    overlay = NULL;
    font = NULL;
    owner = NULL;
}
