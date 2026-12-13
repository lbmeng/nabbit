#pragma once
#include <stdint.h>
#include "options.h"

typedef struct { int fsr, msaa, loading_indicator, shader_prewarm; } Config;
extern Config g_config;
extern uint32_t g_render_size[2], g_render_host[2];
extern float g_rscale[2], g_render_aspect, g_ui_anchor_aspect, g_fsr_lod_bias;
extern volatile float g_preview_box_aspect[4];
extern volatile uint64_t g_preview_box_present[4], g_preview_cam_present;
enum { FXAA_ORIGINAL, FXAA_311 };
enum { HDR_FORMAT_AUTO, HDR_FORMAT_HDR10, HDR_FORMAT_SCRGB };
static inline int config_live_msaa(void) { return nabbit_option_get(NABBIT_MSAA); }
static inline int config_live_vsync(void) { return nabbit_option_get(NABBIT_VSYNC); }
static inline int config_live_fxaa(void) { return 0; }
static inline int config_live_fxaa_mode(void) { return FXAA_ORIGINAL; }
static inline int config_live_hdr(void) { return 0; }
static inline int config_live_hdr_format(void) { return HDR_FORMAT_AUTO; }
static inline int config_live_hdr_scene(void) { return 0; }
static inline int config_live_aniso(void) { return nabbit_option_get(NABBIT_ANISOTROPY); }
static inline int config_live_smooth_gradients(void) { return 0; }
