#include <stdio.h>
#include <string.h>

#include "settings_ui.h"
#include "settings_panel.h"
#include "applet.h"
#include "controls.h"
#include "gamepad.h"
#include "language.h"
#include "language_setting.h"
#include "options.h"
#include "pause.h"
#include "screenshot.h"
#include "host_files.h"
#include "desktop.h"
#include "window_controls.h"

// clang-format off
static const char *const actions[NABBIT_KEY_ACTIONS] = {
    "A", "B", "X", "Y", "左摇杆按下", "右摇杆按下", "L", "R", "ZL", "ZR",
    "+", "−", "十字键左", "十字键上", "十字键右", "十字键下",
    "左摇杆左", "左摇杆上", "左摇杆右", "左摇杆下",
    "右摇杆左", "右摇杆上", "右摇杆右", "右摇杆下", "慢走",
};
// clang-format on

static SettingsPanel panel = {
    .items = {
        [ROW_KEY_PLAYER] = {"键盘玩家", "键鼠输入会与同一玩家的手柄输入合并。", CHOICE},
        [ROW_DEADZONE] = {"摇杆死区", "摇杆松开后仍有移动时，可适当增大死区。", LEVEL},
        [ROW_RUMBLE] = {"震动强度", "调整所有手柄的震动强度，设为 0 可关闭震动。", LEVEL},
        [ROW_DEVICE] = {"配置手柄", "选择要分配玩家或修改按键的手柄。", CHOICE},
        [ROW_PAD_PLAYER] = {"此手柄玩家", "目标玩家已有手柄时，两只手柄会交换位置。", CHOICE},
        [ROW_KEY_ACTION] = {"游戏动作", "选择要用键盘或鼠标触发的动作。", CHOICE},
        [ROW_KEY_SLOT] = {"绑定位置", "每个动作可以绑定两个键，任意一个都能触发。", CHOICE},
        [ROW_KEY_BIND] = {"重新绑定键鼠", "确认后按下新的按键或鼠标按钮。", BINDING},
        [ROW_KEY_RESET] = {"恢复全部键鼠默认绑定", "恢复两个位置的全部默认按键。", ACTION},
        [ROW_PAD_ACTION] = {"游戏按钮", "选择要映射的游戏按钮。", CHOICE},
        [ROW_PAD_BIND] = {"重新绑定手柄", "确认后按下手柄按钮或扳机。", BINDING},
        [ROW_PAD_RESET] = {"恢复此手柄默认绑定", "仅恢复当前手柄的默认按键。", ACTION},
        [ROW_VOLUME] = {"主音量", "调整游戏音量。", LEVEL},
        [ROW_MUTE] = {"后台静音", "切换到其他应用时，自动关闭游戏声音。", TOGGLE},
        [ROW_CHANNELS] = {"输出声道", "选择 5.1 后，音频会按输出设备支持的格式转换。", CHOICE},
        [ROW_AUDIO_DEVICE] = {"音频设备", "选择系统默认可跟随系统切换输出设备。", CHOICE},
        [ROW_FPS] = {"显示 FPS / 帧时间", "在游戏画面左上角显示帧率和帧时间。", TOGGLE},
        [ROW_MSAA] = {"多重采样 MSAA", "平滑三维物体边缘。设备不支持时自动降低采样数。", CHOICE},
        [ROW_ANISO] = {"各向异性过滤", "提高斜视角下纹理的清晰度。", CHOICE},
        [ROW_VSYNC] = {"垂直同步", "减少画面撕裂。关闭后游戏仍保留帧率上限。", TOGGLE},
        [ROW_RESOLUTION] = {"内部分辨率", "调整场景渲染分辨率，窗口尺寸不变。下次启动生效。",
                            CHOICE},
        [ROW_FXAA] = {"快速抗锯齿 FXAA", "平滑最终画面边缘，也会影响游戏内的文字。", TOGGLE},
        [ROW_PAUSE_BACKGROUND] = {"失去焦点时暂停", "切换到其他应用时暂停，返回游戏后自动继续。",
                                  TOGGLE},
        [ROW_PAUSE] = {"暂停游戏", "存档完成后暂停。再次按 Pause 可继续游戏。", ACTION},
        [ROW_FULLSCREEN] = {"切换全屏", "在窗口和无边框全屏之间切换。", ACTION},
        [ROW_SCREENSHOT] = {"保存游戏截图", "保存为 PNG 图片，截图不包含设置面板。", ACTION},
        [ROW_LANGUAGE] = {"语言 / Language", "选择游戏使用的语言。下次启动生效。", CHOICE},
        [ROW_SHOTS] = {"打开截图目录", "查看已保存的游戏截图。", ACTION},
        [ROW_LOGS] = {"打开日志目录", "查看当前和最近几次运行的日志。", ACTION},
    }};

static SDL_Window *game;
static bool visible, release_guard, captured_pad;
static unsigned key_action, key_slot, pad_action;
static SDL_JoystickID selected_pad;
static uint64_t previous_buttons, repeat_at;
static float wheel;

static bool change_language(int step)
{
    int i = nabbit_language_setting_index(), n = NABBIT_APPLICATION_LANGUAGE_COUNT + 1;
    do
        i = (i + step + n) % n;
    while (
        i
        && !nabbit_language_available(nabbit_application_languages[i - 1], nabbit_language_mask()));
    const char *code = i ? nabbit_language_codes[nabbit_application_languages[i - 1]] : "auto";
    return nabbit_language_setting_save(code, nabbit_language_mask());
}

static NabbitOption row_option(int selected)
{
    switch (selected) {
    case ROW_KEY_PLAYER:
        return NABBIT_KEYBOARD_PLAYER;
    case ROW_DEADZONE:
        return NABBIT_DEADZONE;
    case ROW_RUMBLE:
        return NABBIT_RUMBLE;
    case ROW_VOLUME:
        return NABBIT_VOLUME;
    case ROW_MUTE:
        return NABBIT_BACKGROUND_MUTE;
    case ROW_CHANNELS:
        return NABBIT_AUDIO_CHANNELS;
    case ROW_FPS:
        return NABBIT_SHOW_FPS;
    case ROW_MSAA:
        return NABBIT_MSAA;
    case ROW_ANISO:
        return NABBIT_ANISOTROPY;
    case ROW_VSYNC:
        return NABBIT_VSYNC;
    case ROW_RESOLUTION:
        return NABBIT_RESOLUTION;
    case ROW_FXAA:
        return NABBIT_FXAA;
    case ROW_PAUSE_BACKGROUND:
        return NABBIT_PAUSE_BACKGROUND;
    default:
        return NABBIT_OPTION_COUNT;
    }
}

static void set_text(int row, const char *text)
{
    SettingsItem *item = &panel.items[row];
    SDL_utf8strlcpy(item->text, text ? text : "", sizeof item->text);
}

static void binding_name(int row, int code)
{
    if (!code)
        set_text(row, "未绑定");
    else if (row == ROW_PAD_BIND) {
        if (code == -1)
            set_text(row, "默认");
        else if (code == 100 || code == 101)
            set_text(row, code == 100 ? "LT" : "RT");
        else
            set_text(row, SDL_GetGamepadStringForButton(code - 1));
    } else if (code < 0) {
        const char *const mouse[] = {"",         "鼠标左键",   "鼠标中键",
                                     "鼠标右键", "鼠标侧键 1", "鼠标侧键 2"};
        set_text(row, mouse[-code]);
    } else
        set_text(row, SDL_GetScancodeName(code));
}

static void select_device(int step)
{
    SDL_JoystickID ids[8];
    int count = (int)nabbit_gamepad_devices(ids, SDL_arraysize(ids));
    int at = 0;
    for (int i = 0; i < count; ++i)
        if (ids[i] == selected_pad)
            at = i;
    selected_pad = count ? ids[(at + step + count) % count] : 0;
}

static int level_step(NabbitOption option)
{
    if (option == NABBIT_DEADZONE)
        return 1000;
    if (option == NABBIT_RUMBLE)
        return 10;
    if (option == NABBIT_VOLUME)
        return 5;
    return 1;
}

static void refresh(void)
{
    for (int i = 0; i < ROW_COUNT; ++i) {
        SettingsItem *item = &panel.items[i];
        NabbitOption option = row_option(i);
        item->resettable = option != NABBIT_OPTION_COUNT || item->kind == BINDING
                           || i == ROW_LANGUAGE || i == ROW_AUDIO_DEVICE;
        if (option == NABBIT_OPTION_COUNT)
            continue;
        item->value = nabbit_option_get(option);
        item->maximum = nabbit_option_info[option].maximum;
        item->step = level_step(option);
        const char *format = "%d";
        switch (option) {
        case NABBIT_KEYBOARD_PLAYER:
            format = "玩家 %d";
            break;
        case NABBIT_RUMBLE:
        case NABBIT_VOLUME:
            format = "%d%%";
            break;
        case NABBIT_MSAA:
        case NABBIT_ANISOTROPY:
            format = "%d×";
            break;
        case NABBIT_RESOLUTION:
            format = "%dp";
            break;
        default:
            break;
        }
        snprintf(item->text, sizeof item->text, format, item->value);
    }
    panel.player_mask = 1u << (panel.items[ROW_KEY_PLAYER].value - 1);
    int player = 0;
    for (int i = 0; i < NABBIT_GAMEPAD_PLAYERS; ++i) {
        SDL_JoystickID id = nabbit_gamepad_device(i);
        if (id)
            panel.player_mask |= 1u << i;
        if (id && id == selected_pad)
            player = i + 1;
    }
    panel.model = nabbit_gamepad_model(selected_pad);
    if (panel.model == NABBIT_PAD_XBOX_ONE || panel.model == NABBIT_PAD_XBOX360)
        nabbit_gamepad_inputs(selected_pad, panel.inputs);
    set_text(ROW_DEVICE, selected_pad ? SDL_GetGamepadNameForID(selected_pad) : "未连接");
    if (player)
        snprintf(panel.items[ROW_PAD_PLAYER].text, sizeof panel.items[ROW_PAD_PLAYER].text,
                 "玩家 %d", player);
    else
        set_text(ROW_PAD_PLAYER, "未分配");
    panel.items[ROW_DEVICE].disabled = panel.items[ROW_PAD_PLAYER].disabled = !selected_pad;
    panel.items[ROW_PAD_ACTION].disabled = !selected_pad;
    panel.items[ROW_PAD_BIND].disabled = panel.items[ROW_PAD_RESET].disabled = !selected_pad;
    set_text(ROW_KEY_ACTION, actions[key_action]);
    set_text(ROW_KEY_SLOT, key_slot ? "备用" : "主要");
    binding_name(ROW_KEY_BIND, nabbit_controls_binding(key_action, key_slot));
    panel.items[ROW_PAD_ACTION].value = (int)pad_action;
    set_text(ROW_PAD_ACTION, actions[pad_action]);
    panel.items[ROW_PAD_BIND].value = nabbit_gamepad_binding(selected_pad, pad_action);
    binding_name(ROW_PAD_BIND, panel.items[ROW_PAD_BIND].value);
    set_text(ROW_CHANNELS, panel.items[ROW_CHANNELS].value == 6 ? "5.1" : "立体声");
    char audio[1024];
    nabbit_audio_device_get(audio, sizeof audio);
    set_text(ROW_AUDIO_DEVICE, *audio ? audio : "系统默认");
    panel.items[ROW_PAUSE].label = nabbit_pause_requested() ? "继续游戏" : "暂停游戏";
    panel.items[ROW_PAUSE].help = nabbit_pause_requested()
                                      ? "关闭设置并继续游戏。"
                                      : "存档完成后暂停。再次按 Pause 可继续游戏。";
    panel.items[ROW_FULLSCREEN].label =
        SDL_GetWindowFlags(game) & SDL_WINDOW_FULLSCREEN ? "退出全屏" : "进入全屏";
    set_text(ROW_PAUSE, "Pause");
    set_text(ROW_FULLSCREEN, "F11");
    set_text(ROW_SCREENSHOT, "F12");
    set_text(ROW_LANGUAGE, nabbit_language_labels[nabbit_language_setting_index()]);
}

static void close_panel(void)
{
    if (panel.max_players)
        nabbit_applet_controller_cancel();
    panel.min_players = panel.max_players = 0;
    panel.capture = CAPTURE_NONE;
    visible = false;
    release_guard = true;
    nabbit_panel_hide();
}

static void report(bool success)
{
    panel.failed = !success;
}

static void finish_capture(int code)
{
    bool ok = panel.capture == CAPTURE_KEY ? nabbit_controls_bind(key_action, key_slot, code)
                                           : nabbit_gamepad_bind(selected_pad, pad_action, code);
    captured_pad = panel.capture == CAPTURE_PAD;
    panel.capture = CAPTURE_NONE;
    report(ok);
}

static void change_option(NabbitOption option, int step)
{
    int value = nabbit_option_get(option);
    const NabbitOptionInfo *info = &nabbit_option_info[option];
    if (info->maximum == 1)
        value = !value;
    else if (option == NABBIT_AUDIO_CHANNELS)
        value = value == 2 ? 6 : 2;
    else if (option == NABBIT_MSAA || option == NABBIT_ANISOTROPY)
        value = step > 0 ? value * 2 : value / 2;
    else if (option == NABBIT_RESOLUTION) {
        const int sizes[] = {720, 900, 1080, 1440, 2160};
        int at = 2;
        for (int i = 0; i < 5; ++i)
            if (sizes[i] == value)
                at = i;
        value = sizes[SDL_clamp(at + step, 0, 4)];
    } else if (option == NABBIT_KEYBOARD_PLAYER) {
        value = (value - 1 + step + NABBIT_GAMEPAD_PLAYERS) % NABBIT_GAMEPAD_PLAYERS + 1;
    } else
        value += step * level_step(option);
    report(nabbit_option_set(option, SDL_clamp(value, info->minimum, info->maximum)));
}

static void change_audio_device(int step)
{
    if (!SDL_WasInit(SDL_INIT_AUDIO) && !SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        report(false);
        return;
    }
    int count = 0, at = 0;
    char current[1024];
    nabbit_audio_device_get(current, sizeof current);
    SDL_AudioDeviceID *ids = SDL_GetAudioPlaybackDevices(&count);
    if (!ids) {
        report(false);
        return;
    }
    for (int i = 0; i < count; ++i) {
        const char *name = SDL_GetAudioDeviceName(ids[i]);
        if (name && !strcmp(current, name))
            at = i + 1;
    }
    at = (at + step + count + 1) % (count + 1);
    const char *name = at ? SDL_GetAudioDeviceName(ids[at - 1]) : "";
    report(name && nabbit_audio_device_set(name));
    SDL_free(ids);
}

static void change(int direction)
{
    int row = panel.row, step = direction < 0 ? -1 : 1;
    if (panel.items[row].disabled)
        return;
    if (direction && (panel.items[row].kind == ACTION || panel.items[row].kind == BINDING))
        return;
    NabbitOption option = row_option(row);
    if (option != NABBIT_OPTION_COUNT) {
        change_option(option, step);
        return;
    }
    switch (row) {
    case ROW_DEVICE:
        select_device(step);
        break;
    case ROW_PAD_PLAYER: {
        int at = step > 0 ? -1 : 0;
        for (int i = 0; i < NABBIT_GAMEPAD_PLAYERS; ++i)
            if (nabbit_gamepad_device(i) == selected_pad)
                at = i;
        if (selected_pad)
            report(nabbit_gamepad_assign(selected_pad, (at + step + 4) % 4));
        break;
    }
    case ROW_KEY_ACTION:
        key_action = (key_action + step + NABBIT_KEY_ACTIONS) % NABBIT_KEY_ACTIONS;
        break;
    case ROW_KEY_SLOT:
        key_slot ^= 1;
        break;
    case ROW_KEY_BIND:
        panel.capture = CAPTURE_KEY;
        break;
    case ROW_KEY_RESET:
        report(nabbit_controls_reset());
        break;
    case ROW_PAD_ACTION:
        pad_action = (pad_action + step + 16) % 16;
        break;
    case ROW_PAD_BIND:
        if (selected_pad)
            panel.capture = CAPTURE_PAD;
        break;
    case ROW_PAD_RESET:
        if (selected_pad)
            report(nabbit_gamepad_reset(selected_pad));
        break;
    case ROW_AUDIO_DEVICE:
        change_audio_device(step);
        break;
    case ROW_PAUSE:
        nabbit_pause_request(NABBIT_PAUSE_REASON_MANUAL | NABBIT_PAUSE_REASON_BACKGROUND,
                             !nabbit_pause_requested());
        close_panel();
        break;
    case ROW_LANGUAGE:
        report(change_language(step));
        break;
    case ROW_FULLSCREEN:
        nabbit_window_toggle_fullscreen();
        break;
    case ROW_SCREENSHOT:
        nabbit_screenshot_request();
        break;
    case ROW_SHOTS:
        desktop_open_user_folder(game, HOST_SCREENSHOT_DIR);
        break;
    case ROW_LOGS:
        desktop_open_user_folder(game, HOST_LOG_DIR);
        break;
    }
}

static void reset_selected(void)
{
    int row = panel.row;
    NabbitOption option = row_option(row);
    if (option != NABBIT_OPTION_COUNT)
        report(nabbit_option_set(option, nabbit_option_info[option].default_value));
    else if (row == ROW_KEY_BIND)
        report(nabbit_controls_bind(key_action, key_slot,
                                    nabbit_controls_default(key_action, key_slot)));
    else if (row == ROW_PAD_BIND && selected_pad)
        report(nabbit_gamepad_bind(selected_pad, pad_action, -1));
    else if (row == ROW_LANGUAGE)
        report(nabbit_language_setting_save("auto", nabbit_language_mask()));
    else if (row == ROW_AUDIO_DEVICE)
        report(nabbit_audio_device_set(""));
}

static void clear_selected(void)
{
    if (panel.row == ROW_KEY_BIND)
        report(nabbit_controls_bind(key_action, key_slot, 0));
    else if (panel.row == ROW_PAD_BIND && selected_pad)
        report(nabbit_gamepad_bind(selected_pad, pad_action, 0));
}

static void navigate(int direction)
{
    int count = panel.max_players ? ROW_KEY_ACTION : ROW_COUNT;
    panel.row = (panel.row + direction % count + count) % count;
    panel.failed = false;
}

static void category(int step)
{
    if (!panel.max_players)
        panel.row = nabbit_panel_category(panel.row, step);
    panel.failed = false;
}

static void command(SettingsCommand cmd)
{
    if (cmd.action == MENU_NONE)
        return;
    panel.row = cmd.row;
    panel.failed = false;
    switch (cmd.action) {
    case MENU_PREVIOUS:
        change(-1);
        break;
    case MENU_NEXT:
        change(1);
        break;
    case MENU_ACTIVATE:
        change(0);
        break;
    case MENU_LEVEL:
        report(nabbit_option_set(row_option(panel.row), cmd.value));
        break;
    case MENU_PAD_ACTION:
        pad_action = (unsigned)cmd.value;
        break;
    case MENU_CLEAR:
        clear_selected();
        break;
    case MENU_RESET:
        reset_selected();
        break;
    case MENU_CLOSE:
        close_panel();
        break;
    default:
        break;
    }
}

void nabbit_settings_ui_init(SDL_Window *window)
{
    game = window;
}

void nabbit_settings_ui_show(void)
{
    if (visible)
        return;
    visible = release_guard = true;
    panel.row = ROW_KEY_PLAYER;
    panel.failed = panel.gamepad = false;
    wheel = 0;
    select_device(0);
    refresh();
}

bool nabbit_settings_ui_controller_update(void)
{
    unsigned minimum, maximum;
    if (nabbit_applet_controller_request(&minimum, &maximum)) {
        if (!panel.max_players) {
            nabbit_settings_ui_show();
            panel.min_players = minimum;
            panel.max_players = maximum;
            panel.capture = CAPTURE_NONE;
            panel.row = ROW_KEY_PLAYER;
        }
    } else if (panel.max_players) {
        panel.min_players = panel.max_players = 0;
        close_panel();
    }
    return panel.max_players != 0;
}

static void capture_event(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_KEY_DOWN && !event->key.repeat) {
        SDL_Scancode code = event->key.scancode;
        if (code == SDL_SCANCODE_ESCAPE)
            panel.capture = CAPTURE_NONE;
        else if (panel.capture == CAPTURE_KEY && code && code != SDL_SCANCODE_F10
                 && code != SDL_SCANCODE_F11 && code != SDL_SCANCODE_F12
                 && code != SDL_SCANCODE_PAUSE)
            finish_capture(code);
    } else if (panel.capture == CAPTURE_KEY && event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
               && event->button.button && event->button.button <= SDL_BUTTON_X2) {
        finish_capture(-(int)event->button.button);
    } else if (panel.capture == CAPTURE_PAD && event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
               && event->gbutton.which == selected_pad) {
        finish_capture(event->gbutton.button + 1);
    } else if (panel.capture == CAPTURE_PAD && event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION
               && event->gaxis.which == selected_pad
               && event->gaxis.axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER
               && event->gaxis.value > 16000) {
        finish_capture(100 + event->gaxis.axis - SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    }
}

static bool handle_key(const SDL_KeyboardEvent *key)
{
    panel.gamepad = false;
    switch (key->scancode) {
    case SDL_SCANCODE_UP:
        navigate(-1);
        break;
    case SDL_SCANCODE_DOWN:
        navigate(1);
        break;
    case SDL_SCANCODE_LEFT:
        change(-1);
        break;
    case SDL_SCANCODE_RIGHT:
        change(1);
        break;
    case SDL_SCANCODE_TAB:
        category(key->mod & SDL_KMOD_SHIFT ? -1 : 1);
        break;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER:
        if (!key->repeat)
            change(0);
        break;
    case SDL_SCANCODE_DELETE:
        if (!key->repeat)
            clear_selected();
        break;
    case SDL_SCANCODE_HOME:
        if (!key->repeat)
            reset_selected();
        break;
    case SDL_SCANCODE_ESCAPE:
    case SDL_SCANCODE_F10:
        if (!key->repeat)
            close_panel();
        break;
    case SDL_SCANCODE_F11:
    case SDL_SCANCODE_F12:
    case SDL_SCANCODE_PAUSE:
        return false;
    default:
        break;
    }
    return true;
}

bool nabbit_settings_ui_event(const SDL_Event *event)
{
    if (event->type == SDL_EVENT_GAMEPAD_ADDED || event->type == SDL_EVENT_GAMEPAD_REMOVED) {
        if (visible) {
            if (panel.capture == CAPTURE_PAD && event->type == SDL_EVENT_GAMEPAD_REMOVED
                && event->gdevice.which == selected_pad)
                panel.capture = CAPTURE_NONE;
            select_device(0);
            refresh();
        }
        return false;
    }
    if (!visible && event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN
        && (SDL_GetWindowFlags(game) & SDL_WINDOW_INPUT_FOCUS)) {
        SDL_Gamepad *pad = SDL_GetGamepadFromID(event->gbutton.which);
        if (pad && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_START)
            && SDL_GetGamepadButton(pad, SDL_GAMEPAD_BUTTON_BACK)) {
            nabbit_settings_ui_show();
            panel.gamepad = true;
            return true;
        }
    }
    if (!visible)
        return false;
    if (event->type >= SDL_EVENT_WINDOW_FIRST && event->type <= SDL_EVENT_WINDOW_LAST) {
        if (event->window.windowID != SDL_GetWindowID(game))
            return false;
        if (event->type == SDL_EVENT_WINDOW_FOCUS_LOST)
            panel.capture = CAPTURE_NONE;
        nabbit_panel_event(game, event);
        return false;
    }
    if ((event->type == SDL_EVENT_MOUSE_MOTION || event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
         || event->type == SDL_EVENT_MOUSE_BUTTON_UP || event->type == SDL_EVENT_MOUSE_WHEEL
         || event->type == SDL_EVENT_KEY_DOWN)
        && SDL_GetWindowFromEvent(event) != game)
        return false;
    if (panel.capture) {
        capture_event(event);
        return true;
    }
    if (event->type == SDL_EVENT_KEY_DOWN)
        return handle_key(&event->key);
    if (event->type == SDL_EVENT_MOUSE_WHEEL) {
        panel.gamepad = false;
        wheel +=
            event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -event->wheel.y : event->wheel.y;
        int steps = (int)wheel;
        wheel -= steps;
        if (steps)
            navigate(-steps);
    } else if (event->type == SDL_EVENT_MOUSE_MOTION || event->type == SDL_EVENT_MOUSE_BUTTON_DOWN
               || event->type == SDL_EVENT_MOUSE_BUTTON_UP) {
        panel.gamepad = false;
        nabbit_panel_event(game, event);
    }
    return true;
}

static void gamepad_input(uint64_t buttons, uint64_t pressed)
{
#define BUTTON(b) (UINT64_C(1) << SDL_GAMEPAD_BUTTON_##b)
    uint64_t directions =
        BUTTON(DPAD_UP) | BUTTON(DPAD_DOWN) | BUTTON(DPAD_LEFT) | BUTTON(DPAD_RIGHT);
    uint64_t now = SDL_GetTicksNS();
    if (pressed & directions)
        repeat_at = now + 350000000ull;
    else if ((buttons & directions) && now >= repeat_at) {
        pressed |= buttons & directions;
        repeat_at = now + 120000000ull;
    }
    if (pressed)
        panel.gamepad = true;
    if (pressed & BUTTON(EAST)) {
        close_panel();
        return;
    }
    if (pressed & BUTTON(LEFT_SHOULDER))
        category(-1);
    if (pressed & BUTTON(RIGHT_SHOULDER))
        category(1);
    if (pressed & BUTTON(DPAD_UP))
        navigate(-1);
    if (pressed & BUTTON(DPAD_DOWN))
        navigate(1);
    if (pressed & BUTTON(DPAD_LEFT))
        change(-1);
    if (pressed & BUTTON(DPAD_RIGHT))
        change(1);
    if (pressed & BUTTON(WEST))
        reset_selected();
    if (pressed & BUTTON(NORTH))
        clear_selected();
    if (pressed & BUTTON(SOUTH))
        change(0);
#undef BUTTON
}

void nabbit_settings_ui_update(bool focused)
{
    uint64_t buttons = 0;
    bool trigger = false;
    SDL_JoystickID ids[8];
    unsigned count = nabbit_gamepad_devices(ids, SDL_arraysize(ids));
    for (unsigned i = 0; i < count; ++i) {
        SDL_Gamepad *pad = SDL_GetGamepadFromID(ids[i]);
        if (!pad)
            continue;
        if (release_guard && !visible)
            trigger |= SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8000
                       || SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8000;
        for (unsigned button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; ++button)
            if (SDL_GetGamepadButton(pad, button))
                buttons |= UINT64_C(1) << button;
    }
    uint64_t pressed = buttons & ~previous_buttons;
    previous_buttons = buttons;
    // A newly bound button must not activate its menu command on the same press
    if (captured_pad && !buttons)
        captured_pad = false;
    if (visible && focused && !panel.capture && !captured_pad)
        gamepad_input(buttons, pressed);
    if (visible) {
        refresh();
        command(nabbit_panel_update(game, &panel));
    } else if (release_guard && !buttons && !trigger && !SDL_GetMouseState(NULL, NULL)) {
        int count_keys;
        const bool *keys = SDL_GetKeyboardState(&count_keys);
        for (int i = 0; i < count_keys; ++i)
            if (keys[i])
                return;
        release_guard = false;
    }
}

bool nabbit_settings_ui_active(void)
{
    return visible || release_guard;
}
void nabbit_settings_ui_guard(void)
{
    release_guard = true;
}

void nabbit_settings_ui_quit(void)
{
    if (visible)
        close_panel();
    nabbit_panel_quit();
    release_guard = captured_pad = false;
    previous_buttons = repeat_at = 0;
    game = NULL;
}
