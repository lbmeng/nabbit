#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../maxwell/shader.h"
#include "builtin.h"

// ================================================================== built-in shaders
const char *vk_builtin_source_stage(const char *name, int *stage) {
    if (!strcmp(name, "present.vert")) {
        *stage = STAGE_VERTEX;
        // pv[0].x: flip (lower-left origin), pv[1]: uv crop (origin, size). Fullscreen triangle; Vulkan NDC y points down.
        return "#version 450\n"
               "layout(push_constant) uniform P { vec4 a; vec4 crop; } pc;\n"
               "layout(location = 0) out vec2 uv;\n"
               "void main() {\n"
               "  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
               "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
               "  vec2 u = vec2(p.x, pc.a.x > 0.5 ? 1.0 - p.y : p.y);\n"
               "  uv = pc.crop.xy + u * pc.crop.zw;\n"
               "}\n";
    }
    if (!strcmp(name, "present.frag")) {
        *stage = STAGE_FRAGMENT;
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2D t;\n"
               "layout(location = 0) in vec2 uv;\n"
               "layout(location = 0) out vec4 o;\n"
               "void main() { o = vec4(texture(t, uv).rgb, 1.0); }\n";
    }
    if (!strcmp(name, "present.frag.hdr")) {  // (exec.c present_pipeline: BT.2020 -> BT.709, in the HDR encoding)
        *stage = STAGE_FRAGMENT;
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2D t;\n"
               "layout(push_constant) uniform P { vec4 a; vec4 crop; vec4 h; } pc;\n"
               "layout(location = 0) in vec2 uv;\n"
               "layout(location = 0) out vec4 o;\n"
               "vec3 spow(vec3 c, float e) { return sign(c) * pow(abs(c), vec3(e)); }\n"
               "vec3 dec(vec3 c) {\n"
               "  if (pc.h.x > 0.0) return spow(c, pc.h.x);\n"
               "  vec3 a = abs(c);\n"
               "  return sign(c) * mix(a / 12.92, pow((a + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), a));\n"
               "}\n"
               "vec3 enc(vec3 l) {\n"
               "  if (pc.h.x > 0.0) return spow(l, 1.0 / pc.h.x);\n"
               "  vec3 a = abs(l);\n"
               "  return sign(l) * mix(a * 12.92, 1.055 * pow(a, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), a));\n"
               "}\n"
               "void main() {\n"
               "  vec3 c = dec(texture(t, uv).rgb);\n"
               "  c = vec3(dot(vec3(1.6604910, -0.5876411, -0.0728499), c), dot(vec3(-0.1245505, 1.1328999, -0.0083494), c),\n"
               "           dot(vec3(-0.0181508, -0.1005789, 1.1187297), c));\n"
               "  o = vec4(enc(c), 1.0);\n"
               "}\n";
    }
    // (exec.c vk_present_draw_hdr: the game's picture straight into the HDR10 / scRGB window image, as the composition
    // image + hdr.c's encode_frag would make it; h: x gamma (0 sRGB), y tone mapper (0 vanilla), z the picture is
    // BT.2020; lum: x game white, y UI white, z peak (nits), w output (1 PQ, 2 scRGB))
    if (!strcmp(name, "present.frag.out")) {
        *stage = STAGE_FRAGMENT;
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2D t;\n"
               "layout(push_constant) uniform P { vec4 a; vec4 crop; vec4 h; vec4 lum; } pc;\n"
               "layout(location = 0) in vec2 uv;\n"
               "layout(location = 0) out vec4 o;\n"
               "vec3 spow(vec3 c, float e) { return sign(c) * pow(abs(c), vec3(e)); }\n"
               "vec3 srgb_dec(vec3 c) {\n"
               "  vec3 a = abs(c);\n"
               "  return sign(c) * mix(a / 12.92, pow((a + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), a));\n"
               "}\n"
               "vec3 to_bt2020(vec3 c) {\n"
               "  return vec3(dot(vec3(0.6274040, 0.3292820, 0.0433136), c), dot(vec3(0.0690970, 0.9195400, 0.0113612), c),\n"
               "              dot(vec3(0.0163916, 0.0880132, 0.8955950), c));\n"
               "}\n"
               "vec3 from_bt2020(vec3 c) {\n"
               "  return vec3(dot(vec3(1.6604910, -0.5876411, -0.0728499), c), dot(vec3(-0.1245505, 1.1328999, -0.0083494), c),\n"
               "              dot(vec3(-0.0181508, -0.1005789, 1.1187297), c));\n"
               "}\n"
               "vec3 pq(vec3 nits) {\n"
               "  vec3 y = pow(clamp(nits / 10000.0, 0.0, 1.0), vec3(0.1593017578125));\n"
               "  return pow((0.8359375 + 18.8515625 * y) / (1.0 + 18.6875 * y), vec3(78.84375));\n"
               "}\n"
               "void main() {\n"
               "  vec3 c = texture(t, uv).rgb;\n"
               "  c = vec3(isnan(c.x) ? 0.0 : c.x, isnan(c.y) ? 0.0 : c.y, isnan(c.z) ? 0.0 : c.z);\n"
               "  bool vanilla = pc.h.y < 0.5;\n"
               "  vec3 lin = pc.h.x > 0.0 ? spow(c, pc.h.x) : srgb_dec(c);\n"
               "  float s = vanilla ? pc.lum.x : pc.lum.y;\n"
               "  vec3 nits;\n"
               "  if (pc.h.z > 0.5) nits = (vanilla ? to_bt2020(clamp(from_bt2020(lin), 0.0, 1.0)) : lin) * s;\n"
               "  else nits = to_bt2020((vanilla ? clamp(lin, 0.0, 1.0) : lin) * s);\n"
               "  nits = clamp(nits, 0.0, pc.lum.z);\n"
               "  o = vec4(pc.lum.w > 1.5 ? from_bt2020(nits) / 80.0 : pq(nits), 1.0);\n"
               "}\n";
    }
    if (!strcmp(name, "clear.vert")) {
        *stage = STAGE_VERTEX;
        return "#version 450\n"
               "layout(push_constant) uniform P { vec4 c; vec4 d; } pc;\n"
               "void main() {\n"
               "  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
               "  gl_Position = vec4(p * 2.0 - 1.0, pc.d.x, 1.0);\n"
               "}\n";
    }
    // clear.frag.<f|i|u><index>: writes the push-constant colour to colour target <index>
    if (!strncmp(name, "clear.frag.", 11)) {
        *stage = STAGE_FRAGMENT;
        static __thread char buf[512];
        char k = name[11];
        int idx = atoi(name + 12);
        const char *ty = k == 'i' ? "ivec4" : k == 'u' ? "uvec4" : "vec4";
        const char *cv = k == 'i' ? "floatBitsToInt(pc.c)" : k == 'u' ? "floatBitsToUint(pc.c)" : "pc.c";
        snprintf(buf, sizeof buf,
                 "#version 450\n"
                 "layout(push_constant) uniform P { vec4 c; vec4 d; } pc;\n"
                 "layout(location = %d) out %s o;\n"
                 "void main() { o = %s; }\n", idx, ty, cv);
        return buf;
    }
    if (!strcmp(name, "clear.frag.none")) {
        *stage = STAGE_FRAGMENT;
        return "#version 450\nvoid main() {}\n";
    }
    // MSAA depth resolve (exec.c vk_ms_resolve): a fullscreen triangle writing sample 0's depth (and stencil, ".s":
    // VK_EXT_shader_stencil_export), as the single-sample image would have it
    if (!strcmp(name, "resolve.vert")) {
        *stage = STAGE_VERTEX;
        return "#version 450\n"
               "void main() {\n"
               "  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);\n"
               "  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);\n"
               "}\n";
    }
    // FXAA 3.11 Quality (Timothy Lottes'), preset 39, over the game's FXAA input, which holds its luma in alpha (exec.c
    // fxaa_311). No sub-pixel blur and edge thresholds of 0.063 / 0.0312: edges smoothed, textures left sharp.
    // "fxaa.frag.models": the same over 3D models menus draw into the finished picture (exec.c models_fxaa_end): luma
    // from the colour, and only the pixels the models changed (binding 1: the picture before them) and their neighbours.
    if (!strcmp(name, "fxaa.frag") || !strcmp(name, "fxaa.frag.models") || !strcmp(name, "present.frag.fxaa")) {
        *stage = STAGE_FRAGMENT;
        static __thread char buf[8192];
        bool present = !strcmp(name, "present.frag.fxaa");
        snprintf(buf, sizeof buf, "#version 450\n%s%s", present ? "#define PRESENT\n" : name[9] ? "#define MODELS\n" : "",
               "layout(set = 0, binding = 0) uniform sampler2D t;\n"
               "layout(location = 0) out vec4 o;\n"
               "#ifdef PRESENT\n"
               "layout(location = 0) in vec2 uv;\n"
               "#define ALPHA(a) 1.0\n"
               "#else\n"
               "#define ALPHA(a) (a)\n"
               "#endif\n"
               "#ifdef MODELS\n"
               "layout(set = 0, binding = 1) uniform sampler2D before;\n"
               "#endif\n"
               "#if defined(MODELS) || defined(PRESENT)\n"
               "#define LUMA(c) dot((c).rgb, vec3(0.299, 0.587, 0.114))\n"
               "#else\n"
               "#define LUMA(c) (c).a\n"
               "#endif\n"
               // (the search's steps; as a constant array, read by index, the pass took 10% longer on a Radeon iGPU)
               "float stepOf(int i) { return i < 5 ? 1.0 : i == 5 ? 1.5 : i < 10 ? 2.0 : i == 10 ? 4.0 : 8.0; }\n"
               "float luma(vec2 uv) { return LUMA(textureLod(t, uv, 0.0)); }\n"
               "#define AT(x, y) LUMA(textureLodOffset(t, pos, 0.0, ivec2(x, y)))\n"
               "void main() {\n"
               "#ifdef MODELS\n"
               "  ivec2 p = ivec2(gl_FragCoord.xy), hi = textureSize(t, 0) - 1;\n"
               "  bool changed = false;\n"
               "  for (int y = -1; y <= 1; y++)\n"
               "    for (int x = -1; x <= 1; x++) {\n"
               "      ivec2 q = clamp(p + ivec2(x, y), ivec2(0), hi);\n"
               "      changed = changed || texelFetch(t, q, 0).rgb != texelFetch(before, q, 0).rgb;\n"
               "    }\n"
               "  if (!changed) discard;\n"
               "#endif\n"
               "  vec2 rcp = 1.0 / vec2(textureSize(t, 0));\n"
               "#ifdef PRESENT\n"
               "  vec2 pos = uv;\n"
               "#else\n"
               "  vec2 pos = gl_FragCoord.xy * rcp;\n"
               "#endif\n"
               "#if defined(MODELS) || defined(PRESENT)\n"
               "  float lumaM = AT(0, 0), lumaN = AT(0, -1), lumaS = AT(0, 1), lumaW = AT(-1, 0), lumaE = AT(1, 0);\n"
               "#else\n"  // (luma is alpha: two gathers instead of five reads for the pixels that end at the next test)
               "  vec4 se = textureGather(t, pos + 0.5 * rcp, 3), nw = textureGather(t, pos - 0.5 * rcp, 3);\n"
               "  float lumaM = se.w, lumaN = nw.z, lumaS = se.x, lumaW = nw.x, lumaE = se.z;\n"
               "#endif\n"
               "  float rangeMax = max(max(max(lumaN, lumaW), max(lumaE, lumaS)), lumaM);\n"
               "  float range = rangeMax - min(min(min(lumaN, lumaW), min(lumaE, lumaS)), lumaM);\n"
               "  if (range < max(0.0312, rangeMax * 0.063)) { o = textureLod(t, pos, 0.0); o.a = ALPHA(o.a); return; }\n"
               "#if defined(MODELS) || defined(PRESENT)\n"
               "  float lumaNW = AT(-1, -1), lumaSE = AT(1, 1);\n"
               "#else\n"
               "  float lumaNW = nw.w, lumaSE = se.y;\n"
               "#endif\n"
               "  float lumaNE = AT(1, -1), lumaSW = AT(-1, 1);\n"
               "  float lumaNS = lumaN + lumaS, lumaWE = lumaW + lumaE;\n"
               "  float edgeHorz = abs(lumaNW + lumaSW - 2.0 * lumaW) + 2.0 * abs(lumaNS - 2.0 * lumaM) + abs(lumaNE + lumaSE - 2.0 * lumaE);\n"
               "  float edgeVert = abs(lumaSW + lumaSE - 2.0 * lumaS) + 2.0 * abs(lumaWE - 2.0 * lumaM) + abs(lumaNW + lumaNE - 2.0 * lumaN);\n"
               "  bool horzSpan = edgeHorz >= edgeVert;\n"
               "  float lengthSign = horzSpan ? rcp.y : rcp.x;\n"
               "  if (!horzSpan) { lumaN = lumaW; lumaS = lumaE; }\n"
               "  float gradientN = lumaN - lumaM, gradientS = lumaS - lumaM;\n"
               "  bool pairN = abs(gradientN) >= abs(gradientS);\n"
               "  float gradientScaled = max(abs(gradientN), abs(gradientS)) * 0.25;\n"
               "  if (pairN) lengthSign = -lengthSign;\n"
               "  float lumaHalf = ((pairN ? lumaN : lumaS) + lumaM) * 0.5;\n"
               "  vec2 posB = pos + (horzSpan ? vec2(0.0, lengthSign) : vec2(lengthSign, 0.0)) * 0.5;\n"
               "  vec2 off = horzSpan ? vec2(rcp.x, 0.0) : vec2(0.0, rcp.y);\n"
               "  vec2 posN = posB - off * stepOf(0), posP = posB + off * stepOf(0);\n"
               "  float endN = luma(posN) - lumaHalf, endP = luma(posP) - lumaHalf;\n"
               "  bool doneN = abs(endN) >= gradientScaled, doneP = abs(endP) >= gradientScaled;\n"
               "  for (int i = 1; i < 12 && !(doneN && doneP); i++) {  // the last step is taken without a look\n"
               "    if (!doneN) posN -= off * stepOf(i);\n"
               "    if (!doneP) posP += off * stepOf(i);\n"
               "    if (i == 11) break;\n"
               "    if (!doneN) { endN = luma(posN) - lumaHalf; doneN = abs(endN) >= gradientScaled; }\n"
               "    if (!doneP) { endP = luma(posP) - lumaHalf; doneP = abs(endP) >= gradientScaled; }\n"
               "  }\n"
               "  float dstN = horzSpan ? pos.x - posN.x : pos.y - posN.y, dstP = horzSpan ? posP.x - pos.x : posP.y - pos.y;\n"
               "  bool goodSpan = ((dstN < dstP ? endN : endP) < 0.0) != (lumaM < lumaHalf);\n"
               "  float offset = (goodSpan ? 0.5 - min(dstN, dstP) / (dstN + dstP) : 0.0) * lengthSign;\n"
               "  o = vec4(textureLod(t, pos + (horzSpan ? vec2(0.0, offset) : vec2(offset, 0.0)), 0.0).rgb, ALPHA(lumaM));\n"
               "}\n");
        return buf;
    }
    // The game's own FXAA (FXAAMode = Original) as readable code, drawn in place of its translation (exec.c
    // compile_program): the same bindings and the same picture, bit for bit, at half the GPU time of the translation,
    // which runs a loop over a switch (one case per jump target), with 24 registers and a stack, for every pixel.
    // It is FXAA 3.11 with the game's own search and sub-pixel blur. The fma()s and the order of the sums are the
    // game's: its picture depends on them, as exact ties (dstN == dstP, edgeHorz == edgeVert) are common and go by rounding.
    if (!strcmp(name, "fxaa.frag.game")) {
        *stage = STAGE_FRAGMENT;
        return "#version 450\n"
               "layout(std140, set = 1, binding = 1) uniform CB1 { vec4 p; };\n"  // x edge threshold, y blur bias, zw G, B in luma
               "layout(std140, set = 1, binding = 3) uniform CB3 { vec4 sys[2]; };\n"  // [1].zw: 1 / the picture's size
               "layout(set = 1, binding = 32) uniform sampler2D t;\n"
               "layout(location = 1) in vec4 uv;\n"
               "layout(location = 0) out vec4 o;\n"
               "#define LUMA(at) textureLod(t, at, 0.0).a\n"
               "#define LUMA_AT(x, y) textureLodOffset(t, pos, 0.0, ivec2(x, y)).a\n"
               "void main() {\n"
               "  vec2 pos = uv.xy, rcp = sys[1].zw, half_texel = 0.5 / vec2(textureSize(t, 0));\n"
               // (most pixels end at the range test: two gathers instead of five reads)
               "  vec4 se = textureGather(t, pos + half_texel, 3), nw = textureGather(t, pos - half_texel, 3);\n"
               "  float lumaM = se.w, lumaN = nw.z, lumaW = nw.x, lumaS = se.x, lumaE = se.z;\n"
               "  float rangeMax = max(lumaM, max(max(lumaN, lumaW), max(lumaS, lumaE)));\n"
               "  float range = rangeMax - min(lumaM, min(min(lumaN, lumaW), min(lumaS, lumaE)));\n"
               "  if (range < max(rangeMax * 0.16666667, p.x)) { o = vec4(textureLod(t, pos, 0.0).rgb, lumaM); return; }\n"
               "  float lumaNW = nw.w, lumaSE = se.y, lumaNE = LUMA_AT(1, -1), lumaSW = LUMA_AT(-1, 1);\n"
               "  float edgeHorz = abs(lumaSE + fma(lumaE, -2.0, lumaNE)) +\n"
               "                   fma(abs(lumaS + fma(lumaM, -2.0, lumaN)), 2.0, abs(lumaSW + fma(lumaW, -2.0, lumaNW)));\n"
               "  float edgeVert = fma(abs(lumaE + fma(lumaM, -2.0, lumaW)), 2.0, abs(lumaNE + fma(lumaN, -2.0, lumaNW))) +\n"
               "                   abs(lumaSE + fma(lumaS, -2.0, lumaSW));\n"
               "  bool horz = edgeHorz >= edgeVert;\n"
               "  float neighN = horz ? lumaN : lumaW, neighS = horz ? lumaS : lumaE;\n"
               "  float gradN = abs(neighN - lumaM), gradS = abs(neighS - lumaM);\n"
               "  bool pairS = gradN < gradS;\n"
               "  float lengthSign = horz ? rcp.y : rcp.x;\n"
               "  if (!pairS) lengthSign = -lengthSign;\n"
               "  vec2 off = horz ? vec2(rcp.x, 0.0) : vec2(0.0, rcp.y);\n"
               "  vec2 posB = pos + (horz ? vec2(0.0, lengthSign) : vec2(lengthSign, 0.0)) * 0.5;\n"
               "  vec2 posN = fma(off, vec2(-1.5), posB), posP = fma(off, vec2(1.5), posB);\n"
               "  float lumaNN = (lumaM + (pairS ? neighS : neighN)) * 0.5, gradScaled = (pairS ? gradS : gradN) * 0.25;\n"
               "  float sum = lumaS + (lumaE + (lumaN + lumaW));\n"
               "  float sub = fma(1.0 / range, abs(fma(sum, 0.25, -lumaM)), p.y);\n"
               "  sub = min((isnan(sub) ? 0.0 : clamp(sub, 0.0, 1.0)) * 1.3333334, 0.75);\n"
               "  float endN = LUMA(posN), endP = LUMA(posP);\n"
               "  bool doneN = abs(endN - lumaNN) >= gradScaled, doneP = abs(endP - lumaNN) >= gradScaled;\n"
               "  if (doneN) posN += off;\n"
               "  if (doneP) posP -= off;\n"
               // (a side that found its end goes back half a step and looks again from there. Not looking again when a
               // side hasn't moved gives the same picture, but was slower on a Radeon iGPU. The last step is without a look)
               "  for (int i = 0; i < 6 && !(doneN && doneP); i++) {\n"
               "    bool wasN = doneN, wasP = doneP;\n"
               "    if (!wasN) posN = fma(off, vec2(-2.0), posN);\n"
               "    if (!wasP) posP = fma(off, vec2(2.0), posP);\n"
               "    if (i == 5) break;\n"
               "    endN = LUMA(posN);\n"
               "    endP = LUMA(posP);\n"
               "    doneN = abs(endN - lumaNN) >= gradScaled;\n"
               "    doneP = abs(endP - lumaNN) >= gradScaled;\n"
               "    if (!wasN && doneN) posN += off;\n"
               "    if (!wasP && doneP) posP -= off;\n"
               "  }\n"
               "  float dstN = horz ? pos.x - posN.x : pos.y - posN.y, dstP = horz ? posP.x - pos.x : posP.y - pos.y;\n"
               "  bool nearN = dstN < dstP;\n"
               "  bool goodSpan = (lumaM < lumaNN) != ((nearN ? endN : endP) < lumaNN);\n"
               "  float offset = (goodSpan ? lengthSign : 0.0) * (fma(1.0 / (dstN + dstP), -(nearN ? dstN : dstP), sub * 0.125) + 0.5);\n"
               "  vec3 rgb = textureLod(t, pos + (horz ? vec2(0.0, offset) : vec2(offset, 0.0)), 0.0).rgb;\n"
               "  float luma = fma(rgb.b, p.w, fma(rgb.g, p.z, rgb.r * 0.29899999)) + 5.9604645e-8;\n"
               "  o = vec4(rgb * min(fma(sub, fma(sum, 0.25, -luma), luma) * (1.0 / luma), 4.0), lumaM);\n"
               "}\n";
    }
    if (!strcmp(name, "resolve.frag.depth") || !strcmp(name, "resolve.frag.depth.s")) {
        *stage = STAGE_FRAGMENT;
        if (name[18] == '.')
            return "#version 450\n"
                   "#extension GL_ARB_shader_stencil_export : require\n"
                   "layout(set = 0, binding = 0) uniform sampler2DMS d;\n"
                   "layout(set = 0, binding = 1) uniform usampler2DMS s;\n"
                   "void main() {\n"
                   "  ivec2 p = ivec2(gl_FragCoord.xy);\n"
                   "  gl_FragDepth = texelFetch(d, p, 0).r;\n"
                   "  gl_FragStencilRefARB = int(texelFetch(s, p, 0).r);\n"
                   "}\n";
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2DMS d;\n"
               "void main() { gl_FragDepth = texelFetch(d, ivec2(gl_FragCoord.xy), 0).r; }\n";
    }
    if (!strcmp(name, "expand.frag")) {  // (MSAA: a picture into every sample of a multisampled image, exec.c ms_expand)
        *stage = STAGE_FRAGMENT;
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2D c;\n"
               "layout(location = 0) out vec4 o;\n"
               "void main() { o = texelFetch(c, ivec2(gl_FragCoord.xy), 0); }\n";
    }
    if (!strcmp(name, "expand.frag.depth") || !strcmp(name, "expand.frag.depth.s")) {  // (the same for depth / stencil)
        *stage = STAGE_FRAGMENT;
        if (name[17] == '.')
            return "#version 450\n"
                   "#extension GL_ARB_shader_stencil_export : require\n"
                   "layout(set = 0, binding = 0) uniform sampler2D d;\n"
                   "layout(set = 0, binding = 1) uniform usampler2D s;\n"
                   "void main() {\n"
                   "  ivec2 p = ivec2(gl_FragCoord.xy);\n"
                   "  gl_FragDepth = texelFetch(d, p, 0).r;\n"
                   "  gl_FragStencilRefARB = int(texelFetch(s, p, 0).r);\n"
                   "}\n";
        return "#version 450\n"
               "layout(set = 0, binding = 0) uniform sampler2D d;\n"
               "void main() { gl_FragDepth = texelFetch(d, ivec2(gl_FragCoord.xy), 0).r; }\n";
    }
    return NULL;
}

const char *vk_builtin_source(const char *name) {
    int stage;
    return vk_builtin_source_stage(name, &stage);
}
