#include <SDL3/SDL.h>
#include <stdlib.h>

#include "application_id.h"
#include "rt.h"
#include "options.h"
#include "controls.h"
#include "gamepad.h"
#include "window_controls.h"
#include "settings_ui.h"
#include "status_ui.h"
#include "pause.h"
#include "input_replay.h"
#include "nvn/vulkan/hdr.h"

Config g_config = {.msaa = 1};
uint32_t g_render_size[2] = {1920, 1080}, g_render_host[2] = {1920, 1080};
float g_rscale[2] = {1, 1}, g_render_aspect = 16.0f / 9.0f, g_ui_anchor_aspect = 16.0f / 9.0f;
float g_fsr_lod_bias;
volatile float g_preview_box_aspect[4];
volatile uint64_t g_preview_box_present[4], g_preview_cam_present;
volatile uint64_t g_present_count;
bool g_fsr_on, g_fsr_objvel;
int g_hdr_out;
char g_shot_request[256], g_burst_name[200];
int g_burst_left, g_burst_index;
volatile int g_dump_request, g_hudtrace_request;
static SDL_Window *window;
static SDL_AtomicInt window_away = {1};
static int exit_code = 1;

static void graphics_options(void)
{
    g_config.msaa = config_live_msaa();
    g_render_host[1] = (uint32_t)nabbit_option_get(NABBIT_RESOLUTION);
    g_render_host[0] = g_render_host[1] * 16 / 9;
    g_rscale[0] = (float)g_render_host[0] / (float)g_render_size[0];
    g_rscale[1] = (float)g_render_host[1] / (float)g_render_size[1];
    LOG("[graphics] internal resolution %ux%u (guest %ux%u)\n", g_render_host[0], g_render_host[1],
        g_render_size[0], g_render_size[1]);
}

static void release_game_input(void)
{
    int32_t sticks[4] = {0};
    for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player) {
        bool keyboard = player + 1 == (unsigned)nabbit_option_get(NABBIT_KEYBOARD_PLAYER);
        nabbit_input_update_player(player, keyboard || nabbit_gamepad_connected(player), 0, sticks);
        nabbit_gamepad_rumble_player(player, false, 0, SDL_GetTicksNS());
    }
}

static SDL_WindowFlags update_window_state(void)
{
    SDL_WindowFlags flags = SDL_GetWindowFlags(window);
    // SDL window queries stay on the UI thread; the renderer reads the snapshot
    SDL_SetAtomicInt(&window_away, (flags & (SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED)) != 0);
    bool focused = (flags & SDL_WINDOW_INPUT_FOCUS) != 0;
    nabbit_options_focus(focused);
    nabbit_pause_request(NABBIT_PAUSE_REASON_BACKGROUND,
                         nabbit_option_get(NABBIT_PAUSE_BACKGROUND) && !focused);
    return flags;
}

void nabbit_ui_init(void)
{
    nabbit_options_load();
    graphics_options();
    SDL_SetHint(SDL_HINT_APP_ID, NABBIT_APP_ID);
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD))
        FATAL("SDL initialization: %s\n", SDL_GetError());
    window = SDL_CreateWindow("Nabbit", nabbit_option_get(NABBIT_WINDOW_WIDTH),
                              nabbit_option_get(NABBIT_WINDOW_HEIGHT),
                              SDL_WINDOW_VULKAN | SDL_WINDOW_RESIZABLE);
    if (!window)
        FATAL("SDL window: %s\n", SDL_GetError());
    update_window_state();
    nabbit_controls_init();
    nabbit_gamepad_init();
    nabbit_window_controls_init(window, release_game_input);
    nabbit_status_init(window);
    atexit(nabbit_status_quit);
    atexit(nabbit_gamepad_quit);
}

void nabbit_ui_init_for_preparation(void)
{
    nabbit_options_load();
    graphics_options();
    if (!SDL_Init(SDL_INIT_VIDEO))
        FATAL("SDL preparation initialization: %s\n", SDL_GetError());
    window = SDL_CreateWindow("Nabbit graphics preparation", 64, 64,
                              SDL_WINDOW_VULKAN | SDL_WINDOW_HIDDEN);
    if (!window)
        FATAL("SDL preparation window: %s\n", SDL_GetError());
    update_window_state();
}

void nabbit_ui_run(void)
{
    SDL_Event event;
    InputReplay *replay = NULL;
    const char *replay_path = getenv("NABBIT_INPUT_REPLAY");
    if (replay_path) {
        FILE *stream = fopen(replay_path, "rb");
        if (!stream)
            FATAL("cannot open input replay\n");
        const char *error;
        replay = input_replay_read(stream, &error);
        fclose(stream);
        if (!replay)
            FATAL("input replay: %s\n", error);
        LOG("[input] frame-based replay enabled\n");
    }
    uint64_t previous_buttons[NABBIT_LOCAL_PLAYERS] = {0};
    bool previously_paused = false;
    for (;;) {
        while (SDL_PollEvent(&event)) {
            nabbit_gamepad_event(&event);
            if (event.type == SDL_EVENT_QUIT) {
                nabbit_pause_shutdown();
                nabbit_applet_request_exit();
            }
            if (nabbit_settings_ui_event(&event))
                continue;
            nabbit_window_controls_event(&event);
        }
        nabbit_window_controls_update();
        nabbit_status_update(vk_shader_jobs_pending());
        SDL_WindowFlags flags = update_window_state();
        if (nabbit_applet_exit_ready()) {
            nabbit_window_controls_quit();
            input_replay_free(replay);
            rt_exit(0);
        }
        bool paused = nabbit_pause_requested() || nabbit_pause_held();
        if (previously_paused && !paused)
            nabbit_settings_ui_guard();
        previously_paused = paused;
        bool focused =
            (flags & SDL_WINDOW_INPUT_FOCUS) != 0 && !nabbit_settings_ui_active() && !paused;
        uint64_t replay_frame = g_present_count;
        for (unsigned player = 0; player < NABBIT_LOCAL_PLAYERS; ++player) {
            uint64_t held = 0;
            int32_t sticks[4] = {0};
            bool keyboard = player + 1 == (unsigned)nabbit_option_get(NABBIT_KEYBOARD_PLAYER);
            bool connected = keyboard || nabbit_gamepad_connected(player);
            if (replay) {
                uint64_t replay_buttons = input_replay_player_buttons(replay, player, replay_frame);
                if (replay_buttons != previous_buttons[player])
                    LOG("[input] replay frame %llu player %u buttons %#llx\n",
                        (unsigned long long)replay_frame, player + 1,
                        (unsigned long long)replay_buttons);
                previous_buttons[player] = replay_buttons;
                connected = (input_replay_players(replay) & (1u << player)) != 0;
                held = !paused ? replay_buttons : 0;
            } else {
                if (keyboard)
                    held = nabbit_controls_read(SDL_GetKeyboardState(NULL),
                                                SDL_GetMouseState(NULL, NULL), focused, sticks);
                int32_t pad_sticks[4];
                uint64_t buttons = nabbit_gamepad_read_player(player, focused, pad_sticks);
                held = nabbit_controls_merge(held, sticks, buttons, pad_sticks);
            }
            nabbit_input_update_player(player, connected, held, sticks);
            nabbit_gamepad_rumble_player(player, focused && !replay,
                                         nabbit_input_rumble_player(player), SDL_GetTicksNS());
        }
        nabbit_applet_controller_poll();
        if (nabbit_settings_ui_controller_update())
            backend_present_settings();
        SDL_Delay(8);
    }
}

SDL_Window *ui_window(void)
{
    return window;
}
bool ui_window_away(void)
{
    return SDL_GetAtomicInt(&window_away) != 0;
}
void rt_blame(int code)
{
    exit_code = code;
}
int rt_exit_status(void)
{
    return exit_code;
}
void rt_exit(int code)
{
    exit_code = code;
    // Drain before exit() runs destructors registered by Vulkan layers on their first submission
    backend_exit();
    exit(code);
}
void plat_error_box(const char *message)
{
    LOG("Graphics error: %s\n", message);
}
/* Optional post-processing is disabled; native game targets pass through */
void vk_fsr_init(void)
{
}
void vk_fsr_draw(const FsrDraw *draw)
{
    (void)draw;
}
NvnTexture *vk_fsr_map(NvnTexture *texture, bool depth)
{
    (void)depth;
    return texture;
}
NvnTexture *vk_fsr_present(NvnTexture *texture)
{
    return texture;
}
bool vk_fsr_input(NvnTexture *texture)
{
    (void)texture;
    return false;
}
FsrCapProg *vk_fsr_capprog_new(const char *source)
{
    (void)source;
    return NULL;
}
bool vk_fsr_capture(const FsrCapture *capture, FsrCapProg *program, VkPipeline *pipeline,
                    int32_t *base)
{
    (void)capture;
    (void)program;
    (void)pipeline;
    (void)base;
    return false;
}
VkDescriptorBufferInfo vk_fsr_cap_buffer(void)
{
    return (VkDescriptorBufferInfo){0};
}
int vk_hdr_draw(const FsrDraw *draw, uint64_t hash)
{
    (void)draw;
    (void)hash;
    return HDR_PASS_NONE;
}
bool vk_hdr_rt_float(NvnTexture *texture)
{
    (void)texture;
    return false;
}
bool vk_hdr_post_target(NvnTexture *texture)
{
    (void)texture;
    return false;
}
char *vk_hdr_wrap_fs(const char *source, int pass)
{
    (void)pass;
    return strdup(source);
}
char *vk_hdr_guard_fs(const char *source)
{
    return strdup(source);
}
void vk_hdr_params(float out[HDR_NPARAMS])
{
    memset(out, 0, HDR_NPARAMS * sizeof *out);
}
void vk_hdr_present(NvnTexture *texture)
{
    (void)texture;
}
bool vk_hdr_presented_bt2020(void)
{
    return false;
}
float vk_hdr_gamma(void)
{
    return 0;
}
void vk_hdr_variant_used(int pass, bool ready, int state)
{
    (void)pass;
    (void)ready;
    (void)state;
}
void vk_hdr_encode(VkCommandBuffer cb, VkRenderPass pass, TexBackend *texture)
{
    (void)cb;
    (void)pass;
    (void)texture;
    FATAL("HDR output is disabled\n");
}
void vk_hdr_out_params(float h[4], float lum[4])
{
    memset(h, 0, 16);
    memset(lum, 0, 16);
}
void vk_hdr_metadata_values(float *peak, float *average)
{
    *peak = *average = 0;
}
void vk_hdr_analyze(VkCommandBuffer cb, TexBackend *texture)
{
    (void)cb;
    (void)texture;
}
