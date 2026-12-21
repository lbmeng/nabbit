// Render the production settings into an offscreen RGBA target without a game or a desktop
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#include "overlay.h"
#include "graphics/settings_ui.h"
#include "graphics/settings_panel.h"
#include "graphics/controls.h"
#include "language.h"
#include "language_setting.h"
#include "options.h"

#define CHECK(v)                                            \
    do {                                                    \
        if (!(v)) {                                         \
            fprintf(stderr, "line %d: %s\n", __LINE__, #v); \
            exit(1);                                        \
        }                                                   \
    } while (0)
#define VK(call) CHECK((call) == VK_SUCCESS)

static OverlayTarget target;
static VkCommandPool pool;
static VkCommandBuffer cb;
static VkImage image;
static VkImageView view;
static VkFramebuffer fb;
static VkRenderPass clear_pass;
static VkBuffer readback;
static VkDeviceMemory pixels, storage;
static SDL_Window *window;
static bool waiting;
static const char *output;

uint64_t plat_now_ns(void)
{
    return SDL_GetTicksNS();
}
void plat_sleep_until_ns(uint64_t deadline)
{
    (void)deadline;
    abort();
}
bool nabbit_applet_controller_request(unsigned *min, unsigned *max)
{
    *min = 2;
    *max = 4;
    return waiting;
}
void nabbit_applet_controller_cancel(void)
{
    waiting = false;
}

static bool init_device(void)
{
    VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
                             .apiVersion = VK_API_VERSION_1_1};
    VkInstanceCreateInfo inst = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
                                 .pApplicationInfo = &app};
    if (vkCreateInstance(&inst, NULL, &target.inst) != VK_SUCCESS)
        return false;
    uint32_t n = 1;
    VkResult result = vkEnumeratePhysicalDevices(target.inst, &n, &target.phys);
    if ((result != VK_SUCCESS && result != VK_INCOMPLETE) || !n)
        return false;
    VkPhysicalDeviceProperties properties;
    vkGetPhysicalDeviceProperties(target.phys, &properties);
    if (properties.apiVersion < VK_API_VERSION_1_1)
        return false;
    VkQueueFamilyProperties queues[32];
    n = SDL_arraysize(queues);
    vkGetPhysicalDeviceQueueFamilyProperties(target.phys, &n, queues);
    while (target.qfam < n && !(queues[target.qfam].queueFlags & VK_QUEUE_GRAPHICS_BIT))
        ++target.qfam;
    if (target.qfam == n)
        return false;
    float priority = 1;
    VkDeviceQueueCreateInfo q = {.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
                                 .queueFamilyIndex = target.qfam,
                                 .queueCount = 1,
                                 .pQueuePriorities = &priority};
    VkDeviceCreateInfo device = {.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
                                 .queueCreateInfoCount = 1,
                                 .pQueueCreateInfos = &q};
    VK(vkCreateDevice(target.phys, &device, NULL, &target.dev));
    vkGetDeviceQueue(target.dev, target.qfam, 0, &target.queue);
    target.frames = 3;
    VkCommandPoolCreateInfo pc = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
                                  .queueFamilyIndex = target.qfam,
                                  .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT};
    VK(vkCreateCommandPool(target.dev, &pc, NULL, &pool));
    VkCommandBufferAllocateInfo ca = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
                                      .commandPool = pool,
                                      .commandBufferCount = 1,
                                      .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY};
    VK(vkAllocateCommandBuffers(target.dev, &ca, &cb));
    return true;
}

static VkDeviceMemory allocate(VkMemoryRequirements req, VkMemoryPropertyFlags flags)
{
    VkPhysicalDeviceMemoryProperties types;
    vkGetPhysicalDeviceMemoryProperties(target.phys, &types);
    for (unsigned i = 0; i < types.memoryTypeCount; ++i) {
        if (!(req.memoryTypeBits & (1u << i))
            || (types.memoryTypes[i].propertyFlags & flags) != flags)
            continue;
        VkMemoryAllocateInfo info = {.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                                     .allocationSize = req.size,
                                     .memoryTypeIndex = i};
        VkDeviceMemory memory;
        VK(vkAllocateMemory(target.dev, &info, NULL, &memory));
        return memory;
    }
    abort();
}

static void create_surface(int width, int height)
{
    CHECK(SDL_SetWindowSize(window, width, height));
    SDL_SyncWindow(window);
    target.width = width;
    target.height = height;
    VkAttachmentDescription color = {.format = VK_FORMAT_R8G8B8A8_UNORM,
                                     .samples = VK_SAMPLE_COUNT_1_BIT,
                                     .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR,
                                     .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
                                     .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
                                     .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
                                     .finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL};
    VkAttachmentReference ref = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    .colorAttachmentCount = 1,
                                    .pColorAttachments = &ref};
    VkSubpassDependency dep[] = {
        {.srcSubpass = VK_SUBPASS_EXTERNAL,
         .dstSubpass = 0,
         .srcStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT,
         .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
         .dstAccessMask =
             VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT},
        {.srcSubpass = 0,
         .dstSubpass = VK_SUBPASS_EXTERNAL,
         .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
         .dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT,
         .srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
         .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT},
    };
    VkRenderPassCreateInfo rp = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
                                 .attachmentCount = 1,
                                 .pAttachments = &color,
                                 .subpassCount = 1,
                                 .pSubpasses = &subpass,
                                 .dependencyCount = SDL_arraysize(dep),
                                 .pDependencies = dep};
    VK(vkCreateRenderPass(target.dev, &rp, NULL, &clear_pass));
    color.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
    color.initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VK(vkCreateRenderPass(target.dev, &rp, NULL, &target.pass));
    VkImageCreateInfo img = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
                             .imageType = VK_IMAGE_TYPE_2D,
                             .format = color.format,
                             .extent = {width, height, 1},
                             .mipLevels = 1,
                             .arrayLayers = 1,
                             .samples = color.samples,
                             .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                                      | VK_IMAGE_USAGE_TRANSFER_SRC_BIT};
    VK(vkCreateImage(target.dev, &img, NULL, &image));
    VkMemoryRequirements req;
    vkGetImageMemoryRequirements(target.dev, image, &req);
    storage = allocate(req, 0);
    VK(vkBindImageMemory(target.dev, image, storage, 0));
    VkImageViewCreateInfo iv = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                                .image = image,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .format = color.format,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VK(vkCreateImageView(target.dev, &iv, NULL, &view));
    VkFramebufferCreateInfo fi = {.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                                  .renderPass = target.pass,
                                  .attachmentCount = 1,
                                  .pAttachments = &view,
                                  .width = width,
                                  .height = height,
                                  .layers = 1};
    VK(vkCreateFramebuffer(target.dev, &fi, NULL, &fb));
    target.image = image;
    target.format = color.format;
    target.framebuffer = fb;
    VkBufferCreateInfo buf = {.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                              .size = width * height * 8,
                              .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT};
    VK(vkCreateBuffer(target.dev, &buf, NULL, &readback));
    vkGetBufferMemoryRequirements(target.dev, readback, &req);
    pixels =
        allocate(req, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    VK(vkBindBufferMemory(target.dev, readback, pixels, 0));
}

static void free_surface(void)
{
    vkDestroyFramebuffer(target.dev, fb, NULL);
    vkDestroyImageView(target.dev, view, NULL);
    vkDestroyImage(target.dev, image, NULL);
    vkFreeMemory(target.dev, storage, NULL);
    vkDestroyBuffer(target.dev, readback, NULL);
    vkFreeMemory(target.dev, pixels, NULL);
    vkDestroyRenderPass(target.dev, target.pass, NULL);
    vkDestroyRenderPass(target.dev, clear_pass, NULL);
}

static void render(const char *name)
{
    CHECK(overlay_busy() == (name != NULL));
    VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(cb, &begin));
    const Uint8 background[] = {69, 138, 176};
    VkClearValue bg = {.color.float32 = {69 / 255.f, 138 / 255.f, 176 / 255.f, 1}};
    VkRenderPassBeginInfo pass = {.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
                                  .renderPass = clear_pass,
                                  .framebuffer = fb,
                                  .renderArea = {{0, 0}, {target.width, target.height}},
                                  .clearValueCount = 1,
                                  .pClearValues = &bg};
    VkBufferImageCopy copy = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                              .imageExtent = {target.width, target.height, 1}};
    // Render a reference without the final blend, using the very same ImGui frame
    OverlayTarget reference = target;
    reference.image = VK_NULL_HANDLE;
    vkCmdBeginRenderPass(cb, &pass, VK_SUBPASS_CONTENTS_INLINE);
    overlay_draw(cb, &reference);
    vkCmdEndRenderPass(cb);
    vkCmdCopyImageToBuffer(cb, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &copy);

    vkCmdBeginRenderPass(cb, &pass, VK_SUBPASS_CONTENTS_INLINE);
    vkCmdEndRenderPass(cb);
    if (overlay_busy())
        overlay_draw(cb, &target);
    unsigned size_bytes = target.width * target.height * 4;
    copy.bufferOffset = size_bytes;
    vkCmdCopyImageToBuffer(cb, image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &copy);
    VK(vkEndCommandBuffer(cb));
    VkSubmitInfo submit = {
        .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb};
    VK(vkQueueSubmit(target.queue, 1, &submit, VK_NULL_HANDLE));
    VK(vkQueueWaitIdle(target.queue));
    void *p;
    VK(vkMapMemory(target.dev, pixels, 0, VK_WHOLE_SIZE, 0, &p));
    unsigned char *blended = (unsigned char *)p + size_bytes;
    if (output && name && *name) {
        SDL_Surface *shot = SDL_CreateSurfaceFrom(
            target.width, target.height, SDL_PIXELFORMAT_RGBA32, blended, target.width * 4);
        CHECK(shot);
        char path[4096];
        int size = snprintf(path, sizeof path, "%s/%s.png", output, name);
        CHECK(size > 0 && (size_t)size < sizeof path && SDL_SavePNG(shot, path));
        SDL_DestroySurface(shot);
    }
    // The clear color contains no bright pixels. Check for the selection or capture prompt
    const unsigned char *rgba = p;
    unsigned bright = 0;
    for (unsigned i = 0; i < size_bytes; i += 4) {
        bright += rgba[i] > 210;
        unsigned x = i / 4 % target.width, y = i / 4 / target.width;
        // Sample the panel interior, away from the frame, shadow and rounded corners
        if (x < target.width / 4 || x > 3 * target.width / 4 || y < target.height / 6
            || y > 5 * target.height / 6)
            continue;
        for (unsigned c = 0; c < 3; ++c) {
            int expected = (rgba[i + c] * 70 + background[c] * 30 + 50) / 100;
            CHECK(abs(blended[i + c] - expected) <= 2);
        }
    }
    if (name)
        CHECK(bright > target.width * target.height / 300);
    else
        CHECK(!bright);
    vkUnmapMemory(target.dev, pixels);
}

static void draw(const char *name)
{
    nabbit_settings_ui_update(true);
    render(name);
}

static void click_xbox_a(const SettingsPanel *panel, float x, float y)
{
    SDL_Event event = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN};
    event.button.windowID = SDL_GetWindowID(window);
    event.button.button = SDL_BUTTON_LEFT;
    event.button.x = x;
    event.button.y = y;
    nabbit_panel_event(window, &event);
    nabbit_panel_update(window, panel);
    render("");
    event.type = SDL_EVENT_MOUSE_BUTTON_UP;
    nabbit_panel_event(window, &event);
    SettingsCommand command = nabbit_panel_update(window, panel);
    CHECK(command.action == MENU_PAD_ACTION && command.row == ROW_PAD_ACTION && command.value == 1);
    render("");
    event.type = SDL_EVENT_WINDOW_MOUSE_LEAVE;
    nabbit_panel_event(window, &event);
}

// Supply a view directly so testing the photographs never requires the SDL
// hardware classifier to accept a virtual device as a physical controller
static void draw_pad(NabbitPadModel model, const char *name)
{
    SettingsPanel panel = {
        .row = ROW_PAD_ACTION,
        .model = model,
        .items =
            {
                [ROW_PAD_ACTION] = {.label = "游戏按钮",
                                    .help = "选择要映射的游戏按钮。",
                                    .kind = CHOICE,
                                    .text = "A"},
                [ROW_PAD_BIND] =
                    {.label = "重新绑定手柄", .kind = BINDING, .value = -1, .text = "默认"},
                [ROW_PAD_RESET] = {.label = "恢复此手柄默认绑定", .kind = ACTION},
            },
        .inputs =
            {
                SDL_GAMEPAD_BUTTON_EAST + 1,
                SDL_GAMEPAD_BUTTON_SOUTH + 1,
                SDL_GAMEPAD_BUTTON_NORTH + 1,
                SDL_GAMEPAD_BUTTON_WEST + 1,
                SDL_GAMEPAD_BUTTON_LEFT_STICK + 1,
                SDL_GAMEPAD_BUTTON_RIGHT_STICK + 1,
                SDL_GAMEPAD_BUTTON_LEFT_SHOULDER + 1,
                SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER + 1,
                100,
                101,
                SDL_GAMEPAD_BUTTON_START + 1,
                SDL_GAMEPAD_BUTTON_BACK + 1,
                SDL_GAMEPAD_BUTTON_DPAD_LEFT + 1,
                SDL_GAMEPAD_BUTTON_DPAD_UP + 1,
                SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1,
                SDL_GAMEPAD_BUTTON_DPAD_DOWN + 1,
            },
    };
    strcpy(panel.items[ROW_DEVICE].text, model == NABBIT_PAD_XBOX360    ? "Xbox 360 Controller"
                                         : model == NABBIT_PAD_XBOX_ONE ? "Xbox Wireless Controller"
                                                                        : "USB Gamepad");
    nabbit_panel_update(window, &panel);
    render(name);
    // In the default layout both the physical A button and its side key select game B
    if (target.width == 1280 && model != NABBIT_PAD_GENERIC) {
        click_xbox_a(&panel, 938, 348);
        if (model == NABBIT_PAD_XBOX_ONE)
            click_xbox_a(&panel, 788, 255);
        else
            click_xbox_a(&panel, 812, 268);
    }
}

static void key(SDL_Scancode code)
{
    SDL_Event event = {.type = SDL_EVENT_KEY_DOWN};
    event.key.scancode = code;
    event.key.windowID = SDL_GetWindowID(window);
    CHECK(nabbit_settings_ui_event(&event));
}

int main(int argc, char **argv)
{
    output = argc == 2 ? argv[1] : NULL;
    if (!init_device()) {
        if (target.inst)
            vkDestroyInstance(target.inst, NULL);
        return 77;
    }
    CHECK(SDL_SetHintWithPriority(SDL_HINT_VIDEO_DRIVER, "dummy", SDL_HINT_OVERRIDE));
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    window = SDL_CreateWindow("Settings test", 1280, 720, SDL_WINDOW_RESIZABLE);
    CHECK(window);
    nabbit_options_load();
    nabbit_controls_init();
    nabbit_language_setting_load(0x7fff);
    nabbit_language_init(0x7fff, "en-US");
    nabbit_settings_ui_init(window);
    nabbit_settings_ui_show();
    create_surface(1280, 720);
    draw("devices");
    key(SDL_SCANCODE_TAB);
    draw("keyboard");
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_DOWN);
    key(SDL_SCANCODE_RETURN);
    draw("binding");
    key(SDL_SCANCODE_ESCAPE);
    key(SDL_SCANCODE_TAB);
    draw("pad");
    draw_pad(NABBIT_PAD_GENERIC, "generic-pad");
    draw_pad(NABBIT_PAD_XBOX360, "xbox-360");
    draw_pad(NABBIT_PAD_XBOX_ONE, "xbox-one");
    key(SDL_SCANCODE_TAB);
    draw("sound");
    key(SDL_SCANCODE_TAB);
    draw("graphics");
    key(SDL_SCANCODE_TAB);
    draw("window");
    key(SDL_SCANCODE_TAB);
    draw("language");
    free_surface();
    create_surface(640, 480);
    draw("language-640");
    draw_pad(NABBIT_PAD_XBOX_ONE, "xbox-one-640");
    key(SDL_SCANCODE_TAB);
    draw("devices-640");
    free_surface();
    create_surface(320, 240);
    draw("devices-320");
    free_surface();
    create_surface(1920, 1080);
    waiting = true;
    CHECK(nabbit_settings_ui_controller_update());
    draw("controller");
    key(SDL_SCANCODE_ESCAPE);
    CHECK(!overlay_busy() && !waiting);
    draw(NULL);
    nabbit_settings_ui_quit();
    overlay_shutdown();
    free_surface();
    vkDestroyCommandPool(target.dev, pool, NULL);
    vkDestroyDevice(target.dev, NULL);
    vkDestroyInstance(target.inst, NULL);
    SDL_DestroyWindow(window);
    SDL_Quit();
    puts("Settings pages, capture prompt, resizing and dismissal passed");
    return 0;
}
