/**
 * Boot-screen inversion. The client boots on white screens (the Bungie splash and the loading
 * screens before the title), and this layer turns them dark with light marks until the title
 * screen arrives, and paints the game's splash-to-title dissolve Dawn blue on the way.
 *
 * Every frame the finished game frame is copied and redrawn through a small pixel shader on one
 * full-screen quad in Dear ImGui's background draw list (so everything Dawn draws stays on top).
 * Per pixel, on the stored values, bright pixels are inverted and dark pixels are blended most of
 * the way towards a deep blue wash (their own colour stays under it, so the title is never a flat
 * field), and where the line between the two lies depends on the phase:
 *   - boot (a splash is up): the line sits under the Bungie letters (luma 0.27) and the tricorn
 *     (0.22), which stay inverted like the splash around them; only pixels darker than 0.16 take
 *     the wash. On a splash nothing is that dark except the title showing through the dissolve.
 *   - closing (the dissolve has begun or the title-screen state was entered): the line moves up
 *     to 0.45..0.60, so the whole title (background 0.10, filigree up to 0.45) takes the wash and
 *     only the splash remnants and the title's white text are still inverted; the inverted part
 *     is dimmed too, so the blue blob reads as the bright thing on screen.
 * The inverted boot screens are also scaled down and tinted, so they read near-black navy with the
 * white marks (the loading pattern, the tricorn, the BUNGiE letters) a faint blue. Everything is
 * inverted alike: the sky-blue tittle of the i in BUNGiE comes out orange, which is wanted.
 * The game's dissolve is the title fading in through an organic mask over the fading splash, so
 * the blob comes out as a deep blue field spreading over the dark splash, the title's shapes
 * faintly inside it. Once the frame under the effect reads as the title screen the effect fades
 * to nothing and the layer ends. Dark frames in the boot phase (a fade or a gap) get no wash, so
 * black stays black.
 *
 * The phase line, the wash gain and the strength are decided on the CPU from a grid of texels
 * read back from the frame each frame, and handed to the shader in the quad's vertex colour.
 * Without the shader (compile failure) a fixed-function inversion runs on bright frames, as the
 * first version of this layer did, and ends at the first dark frame after the title-screen state.
 *
 * Since 2026-09-21 the Bungie splash is dark by its own textures (the bootflow texture override carries the
 * marble, the haze, the turning square and the wordmark recoloured with this layer's rule, the tittle fully
 * inverted), so the strength is also gated by the frame's mean brightness (kGateDark..kGateBright): only the
 * loading screen, which no texture override reaches, is still inverted here, and a dark frame passes through.
 *
 * Nor does the layer end at the title any more: the loading screen behind Enter (before character select) is
 * the same bright screen, so once the title has been seen the layer stays ARMED, inverting bright frames under
 * the same gate, until the client enters a state outside the boot flow and character select (the world
 * loading), or a time limit. Character select itself is dark by its own textures (the splash marble again),
 * so only its loading screen is touched and its cards and text are left alone.
 */

#include "graphics_splash_invert.h"
#include "graphics_select_light.h"

// The settings tree names a field "interface", which the COM headers behind d3d11.h turn into a
// macro, so the settings header is read before any of them.
#include "../../../../core/settings/settings.h"

#include <Windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <d3d11.h>
#include <string_view>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <imgui.h>
#include <imgui_impl_dx11.h>

#include "../../../../core/logging/log.h"
#include "graphics_select_key_light.h"

namespace sunrise::client::hooks::graphics::renderer::splash_invert {
namespace {

/** Texels sampled across and down the frame: 120 px apart at 1080p, so a blob is seen at once. */
constexpr UINT kSampleColumns = 16;
constexpr UINT kSampleRows = 9;
/** Texels sampled per frame, held in one row of the staging texture. */
constexpr UINT kSampleCount = kSampleColumns * kSampleRows;
/** Fixed-function fallback: mean brightness above which a frame is a white boot screen. */
constexpr float kBrightThreshold = 0.5F;
/** A sampled texel darker than this is the title showing through the dissolve (the splash has
 * nothing under the Bungie letters at 0.27). */
constexpr float kBlobSample = 0.16F;
/** A frame at least this bright... */
constexpr float kBlobFrameMean = 0.45F;
/** ...with at least this share of blob texels is the dissolve starting (the tricorn covers ~1 %). */
constexpr float kBlobShareStart = 0.02F;
/** Below this mean a boot-phase frame is a fade or a gap: no wash, dark stays dark. */
constexpr float kWashFrameMean = 0.35F;
/** The title screen reads darker than this on average (it measures 0.07..0.13; a splash fading to
 * black crosses the window below in ~150 ms, too short for the frames required)... */
constexpr float kTitleMeanMax = 0.22F;
/** ...but brighter than this (a black gap is not the title)... */
constexpr float kTitleMeanMin = 0.04F;
/** ...with at most this share of bright texels (splash remnants are large, the title's text is not). */
constexpr float kBrightSample = 0.65F;
constexpr float kTitleBrightShare = 0.05F;
/** Frames in a row that must read as the title before the fade-out is scheduled. */
constexpr unsigned kTitleFramesNeeded = 3;
/** The phase line moves from the boot rule to the closing rule over this after the state... */
constexpr ULONGLONG kRuleInMs = 200;
/** ...and over this when the dissolve itself was what was noticed. */
constexpr ULONGLONG kRuleInFastMs = 80;
/** Shortest closing before the frame is judged. */
constexpr ULONGLONG kHoldMs = 200;
/** Wait after the title is first seen before the fade; the blob has filled the screen by then. */
constexpr ULONGLONG kFadeDelayMs = 150;
/** The effect crossfades out over this once the title screen is under it. */
constexpr ULONGLONG kFadeOutMs = 700;
/** A closing that never sees the title fades the effect after this regardless. */
constexpr ULONGLONG kClosingLimitMs = 30'000;
/** Diagnostic: readings are traced for this long after the closing starts. */
constexpr ULONGLONG kTraceMs = 3'000;
/** Diagnostic: the first frames are traced for this long. */
constexpr ULONGLONG kStartTraceMs = 500;
/** Without a brightness reading the closing simply holds this long before fading. */
constexpr ULONGLONG kBlindHoldMs = 1'500;
/** The boot screens are long over by this; past it the layer stands down for good (boot and closing only). */
constexpr ULONGLONG kBootLimitMs = 180'000;
/** Armed for the menus at most this long after the title; the world's own bright frames are never touched. */
constexpr ULONGLONG kMenusLimitMs = 30 * 60'000;
/** Buffer 0 is the back buffer the game just finished drawing. */
constexpr UINT kBackBufferIndex = 0;
/** One mip, one slice, one sample: plain 2D copy targets. */
constexpr UINT kSingleLevel = 1;
constexpr UINT kSingleSample = 1;
/** Largest value of an 8-, 10- and 16-bit channel. */
constexpr float kEightBitMax = 255.0F;
constexpr float kTenBitMax = 1023.0F;
constexpr float kSixteenBitMax = 65535.0F;
/** Every channel of the render target takes part in the blend. */
constexpr UINT kAllSamples = 0xFFFFFFFFU;
/** Fields of a 10-10-10-2 texel. */
constexpr std::uint32_t kTenBitMask = 0x3FFU;
constexpr unsigned kTenBitGreenShift = 10;
constexpr unsigned kTenBitBlueShift = 20;
/** Two-bit alpha of that layout. */
constexpr unsigned kTwoBitAlphaShift = 30;
constexpr float kTwoBitMax = 3.0F;
/** Channel count in the mean. */
constexpr float kChannelCount = 3.0F;
/** Full scale of one 8-bit vertex colour channel. */
constexpr float kColourScale = 255.0F;
/** Texture slot the shader reads the frame copy from; slot 0 is Dear ImGui's own. */
constexpr UINT kFrameSlot = 1;
/** The scene depth (the game's own buffer, read in place), for character creation's backdrop. */
constexpr UINT kDepthSlot = 2;
/** The scene before the game's interface drew over it, for character creation. */
constexpr UINT kSceneSlot = 3;
/** The scene stencil, whose figure bit tells character creation's floor from the figure. */
constexpr UINT kStencilSlot = 4;
/** Shader-source buffer; the template below fits with room to spare. */
constexpr std::size_t kShaderSourceCapacity = 36864;
/** Longest compiler message that is copied into the log. */
constexpr int kCompilerMessageLimit = 200;

// The shader's shape, in luma of the frame under it (0..1, on the stored values).
/** Boot rule: the wash ends and the inversion begins at this luma... */
constexpr float kBootLineStart = 0.16F;
/** ...and the inversion is full from this one (the tricorn at 0.22 and the letters at 0.27 are in). */
constexpr float kBootLineFull = 0.24F;
/** Closing rule: the same line, moved above the whole title (filigree up to 0.45). */
constexpr float kClosingLineStart = 0.45F;
constexpr float kClosingLineFull = 0.60F;
/** Closing rule: the inverted part (splash remnants) is dimmed to this, so the blob is the bright thing. */
constexpr float kClosingInvertedGain = 0.6F;
/** The inverted boot screens are scaled by this... */
constexpr float kBootGain = 0.45F;
/** ...and tinted by this (per channel), so the inverted grey reads near-black navy and the white marks
 * read a faint blue ("the opening screen that is now inverted should be a lot darker with the white
 * logo/lines being faintly blue", 2026-09-20). Before: the loading screen inverted to luma 0.22 in the
 * middle with its lines and tricorn at 0.71 grey; now about 0.06 and 0.20 blue-grey. The closing dim
 * still applies on top. */
/* Project Solstice: neutral instead, so the splash shows Bungie's own palette ("El logo de Bungie luce azulado", then
 * "su paleta de colores", 2026-12-11), at the blue tint's luma (0.70) so every brightness rule below sees the same
 * levels. Dawn's tint was (0.55, 0.72, 1.0). */
constexpr float kBootTintRed = 0.70F;
constexpr float kBootTintGreen = 0.70F;
constexpr float kBootTintBlue = 0.70F;
/** The Bungie splash is dark by its own textures since 2026-09-21 (the bootflow texture override carries a
 * pre-darkened marble, wordmark and turning square: "recolor the bungie logo before it gets loaded ... so we
 * don't have to do a hacky inversion fix"), so this layer only acts on frames that read bright, which is the
 * loading screen before it (drawn from nothing the texture override can reach). The strength follows the
 * frame's mean between these two values: the loading screen reads ~0.8, the dark splash and the title ~0.1,
 * so a dark frame passes through untouched and the wash never paints it. */
constexpr float kGateDark = 0.25F;
constexpr float kGateBright = 0.45F;
/** The Dawn logo blue (#0859F2) at this gain is what the wash is made of. 0.6 filled the screen with
 * a bright saturated blue the moment the dissolve completed, which read as a flash. */
constexpr float kWashGain = 0.4F;
/** Share of a dark pixel that the wash takes; the rest is the frame's own colour, so the title's
 * shapes stay visible inside the blue instead of the blue being a flat field. */
constexpr float kWashBlend = 0.7F;
constexpr float kLogoRed = 8.0F / kColourScale;
constexpr float kLogoGreen = 89.0F / kColourScale;
constexpr float kLogoBlue = 242.0F / kColourScale;
/** Once the layer has had its way a frame never reads brighter than this on average: the inverted loading screen
 * reads ~0.095, but a crossfade between it (or the flat grey that follows it) and the dark marble is a mid-grey
 * frame that neither the inversion nor the gate can make dark on its own, and it showed ("there is a slight white
 * transition for a bit after launching past the title screen", 2026-09-21). The output is dimmed so that a uniform
 * frame of the measured mean would read this; a frame already darker is never dimmed. The dim rides in the quad's
 * vertex alpha. */
constexpr float kTargetLuma = 0.10F;
/** The dim only touches frames whose mean is above these (a ramp): the title reads 0.10 (its blue channel is
 * high) and character select 0.09, and neither must be touched, or the filigree takes the draw for the end of
 * the title. */
constexpr float kDimFloorLow = 0.12F;
constexpr float kDimFloorHigh = 0.18F;
/** A frame drawn at this strength or more is a bright screen being inverted (covering()). */
constexpr float kCoveringStrength = 0.5F;
/** The loading emblem of the marble waiting screen after the loading screen behind Enter ("can the second part
 * have the same slightly blue loading icon", 2026-09-21): the game draws the boot loading screen's figure (the
 * lattice and the morphing shape) small at the bottom right in neutral grey, up to (56, 56, 56), which all but
 * vanishes on the dark marble. The recoloured marble lies on the boot tint's hue line (red = 0.55 blue), the
 * emblem does not, so inside this window, on frames as dark as that screen, pixels whose red exceeds 0.55 of
 * their blue are shifted onto the tint's hue at their own brightness, which is what the boot screen's marks read. */
constexpr float kEmblemLeft = 0.82F;
constexpr float kEmblemTop = 0.70F;
constexpr float kEmblemRight = 0.99F;
constexpr float kEmblemBottom = 0.98F;
/** The rule is on while the sampled grid holds no saturated texel (character select's class cards and the title's
 * icon are saturated, the marble waiting screen and its grey emblem are not: 0 there, 0.014 and up on the title,
 * 0.04 on character select, at 16:9 and 21:9 alike), fading out between these shares... */
constexpr float kEmblemSaturatedStart = 0.005F;
constexpr float kEmblemSaturatedFull = 0.02F;
/** ...and only on a dark frame: off above this channel mean (the loading screen reads 0.7, the waiting screen
 * 0.07 at 16:9 and 0.09 at 21:9; a mean window tight round the waiting screen, 0.078..0.086, was aspect-bound and
 * left the emblem grey at 21:9)... */
constexpr float kEmblemMeanOn = 0.12F;
constexpr float kEmblemMeanOff = 0.16F;
/** ...a texel counts as saturated when its channels differ by more than this (stored values). */
constexpr float kSaturatedTexel = 0.25F;
/** ...red minus 0.55 blue, stored values, between which a pixel becomes emblem (the marble scatters within +-0.01)... */
constexpr float kEmblemChromaLow = 4.0F / kColourScale;
constexpr float kEmblemChromaHigh = 12.0F / kColourScale;
/** ...and the luma above which a pixel is not emblem (light text, the cursor). */
constexpr float kEmblemLumaCap = 0.30F;
/** The emblem's brightness gain on top of the hue shift. */
constexpr float kEmblemGain = 1.1F;
/** Pixel-shader constant-buffer slot for the emblem rule; Dear ImGui's pixel shader binds none. */
constexpr UINT kParamsSlot = 0;
/** Luma of the boot tint: what a white texel inverts to, before the gain. */
constexpr float kTintLuma = 0.299F * kBootTintRed + 0.587F * kBootTintGreen + 0.114F * kBootTintBlue;

/**
 * The shader. It shares Dear ImGui's vertex layout, reads the frame copy at its own pixel, and
 * takes strength, phase line and wash gain from the quad's vertex colour (red, green, blue) and the
 * dim from its alpha.
 */
constexpr const char* kShaderTemplate = R"(
struct PS_INPUT { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };
Texture2D frame : register(t%u);
Texture2D<float> sceneDepth : register(t%u);
Texture2D<float4> sceneColor : register(t%u);
Texture2D<uint2> sceneStencil : register(t%u);
cbuffer Emblem : register(b0)
{
    float4 emblem;      // strength (0..1), tint red / blue ratio, selection backdrop pass, light cycle
    float4 emblemRamp;  // red-minus-ratio-blue low, high (stored values), luma cap, gain
    float4 emblemBox;   // loading bounds, or selection centre xy, scale, fade
    float4 emblemTint;  // the boot tint at unit luma (unused); w: 0 no scene copies, 2 the depth and the scene,
                        // 3 the creation backdrop before the interface, 4 that backdrop already drawn
};
// Pixel distances in the centred 1080-high menu canvas. The native character
// cards and action popups must stay interactive, including at other aspect ratios.
float grain(float2 p)
{
    float3 h = frac(float3(p.xyx) * float3(0.1031,0.1030,0.0973));
    h += dot(h, h.yzx + 33.33);
    return frac((h.x + h.y) * h.z);
}

float cloud(float2 p)
{
    float2 cell = floor(p);
    float2 f = smoothstep(0, 1, frac(p));
    return lerp(lerp(grain(cell), grain(cell + float2(1,0)), f.x),
                lerp(grain(cell + float2(0,1)), grain(cell + 1), f.x), f.y);
}

float stroke(float distanceToLine)
{
    return 1 - smoothstep(0.2, 1.4, abs(distanceToLine) * emblemBox.z);
}

// The side ornament follows the native 474 x 96 nameplates. Sample both ends
// of the row so an empty slot or an open action panel does not get a badge.
float3 slotOrnament(float2 q, float3 d)
{
    float row = clamp(round((q.y - 26) / 112), -1, 1);
    float y = 26 + row * 112;
    float2 v = q - float2(695, y);
    bool inBounds = all(abs(v) <= 52);
    float2 at = emblemBox.xy + float2(0, y) * emblemBox.z;
    float3 a = frame.Load(int3(at + float2(197,28) * emblemBox.z, 0)).rgb;
    float3 b = frame.Load(int3(at + float2(570,26) * emblemBox.z, 0)).rgb;
    float3 middle = frame.Load(int3(at + float2(695,0) * emblemBox.z, 0)).rgb;
    bool populated = max(a.r,max(a.g,a.b)) >= 0.10 && max(b.r,max(b.g,b.b)) >= 0.18;
    bool visible = max(middle.r,max(middle.g,middle.b)) >= 0.014 && max(d.r,max(d.g,d.b)) < 0.17;
    float radius = abs(v.x) + abs(v.y);
    float aa = 0.75 / emblemBox.z;
    float square = max(abs(v.x), abs(v.y));
    float guide = max(stroke(radius - 47), stroke(square - 27));
    float3 result = lerp(d, float3(0.66,0.64,0.59), guide * 0.22);
    result = lerp(result, float3(0.31,0.31,0.33), 1-smoothstep(37-aa,37+aa,radius));
    float ring = 1-smoothstep(1-aa,1+aa,abs(radius-39));
    float gem = abs(v.x) + abs(v.y-12);
    float lower = abs(gem-13) - 4;
    float tip = v.y + 20 - abs(v.x);
    float upper = max(max(-tip,tip-10),abs(v.x)-15);
    float inner = max(max(-tip-10,tip+1),abs(v.x)-13);
    float mark = 1-smoothstep(-aa,aa,min(lower,min(upper,inner)));
    float3 badge = lerp(result, float3(0.87,0.78,0.29), max(mark, ring));
    return inBounds && populated && visible ? badge : d;
}

// Drifting motes in two depth layers. Each point stays inside its cell;
// wrap the seed every 32 rows so the cycle boundary is continuous.
float dustLayer(float2 uv, float cycle, float softness)
{
    uv.y -= 32 * cycle;
    float2 cell = floor(uv);
    cell.y = frac(cell.y / 32) * 32;
    float seed = grain(cell);
    float2 centre = 0.22 + 0.56 * float2(seed, grain(cell + 18.7));
    centre.x += 0.07 * sin(6.283185 * (seed + cycle * 3));
    float2 offset = (frac(uv) - centre) / softness;
    return saturate(1 - dot(offset,offset)) * smoothstep(0.18,0.9,seed);
}

// The light shaft from the top left, in centred 1080p canvas pixels: its
// strength and the dust drifting in it, animated over a 64-second cycle.
float shaftAcross(float2 p)
{
    return (p.x - (245 + 0.36 * p.y)) / (138 + 0.09 * p.y);
}

float shaft(float2 p, out float motes)
{
    float cycle = emblem.w;
    float angle = 6.283185 * cycle;
    float u = shaftAcross(p);
    float beam = 0;
    motes = 0;
    [branch] if (abs(u) < 2.2 && p.y < 760)
    {
        float2 drift = float2(sin(4*angle), cos(3*angle));
        float streaks = cloud(float2(u*5.2,1.3) + drift*0.65);
        float haze = cloud(p / float2(87,124) + drift);
        float core = exp2(-32 * (u+0.28)*(u+0.28));
        float spread = exp2(-1.38*u*u);
        float edge = smoothstep(-2.1,-1.1,u) * (1-smoothstep(1.0,2.2,u));
        beam = (spread * (0.53 + 0.35*streaks + 0.35*haze) + 0.29*core)
             * edge * (1-smoothstep(30,760,p.y)) * (1-0.40*saturate(p.y/600));
        float2 dust = float2(p.x - 0.19*p.y,p.y);
        motes = beam * (dustLayer(dust/16,cycle,0.088)
                      + 0.65*dustLayer(dust/27 + 9.7,cycle*2,0.092));
    }
    return beam;
}

// Detect the native bright room when the pre-interface backdrop pass is unavailable.
bool brightBackdrop()
{
    float3 a = frame.Load(int3(emblemBox.xy + float2(-900,-500) * emblemBox.z, 0)).rgb;
    float3 b = frame.Load(int3(emblemBox.xy + float2(900,500) * emblemBox.z, 0)).rgb;
    float3 c = frame.Load(int3(emblemBox.xy + float2(-120,500) * emblemBox.z, 0)).rgb;
    return dot(a + b + c, float3(0.299,0.587,0.114)) > 1.2;
}

// On the light wall the shaft cannot brighten white, so the wall around it is
// shaded a little and the shaft itself is warmed, with its dust on top.
float3 creationLight(float2 q, float3 d)
{
    float2 p = q + float2(960,540);
    float motes = 0;
    float beam = shaft(p, motes);
    float3 warm = float3(1,0.93,0.80);
    float region = (1-smoothstep(560,900,p.x)) * (1-0.5*smoothstep(700,1080,p.y));
    float3 c = d * (1 - 0.20 * region * (1 - saturate(1.6 * beam)));
    c = lerp(c, saturate(c * warm * 1.08 + warm * 0.10 * beam), saturate(beam));
    return saturate(c + warm * 0.25 * motes);
}

float luma(float3 c)
{
    return dot(c, float3(0.299,0.587,0.114));
}

// The scene depth at a frame pixel. Reversed depth: 0 is the far plane, where the
// backdrop is drawn; the figure and the floor are nearer.
float depthAt(float2 pos)
{
    uint w, h, fw, fh;
    sceneDepth.GetDimensions(w, h);
    frame.GetDimensions(fw, fh);
    return sceneDepth.Load(int3(pos * float2(w,h) / float2(fw,fh), 0));
}

// Both rooms use the same canvas coordinates, including the floor. No native wall
// colour or camera offset enters the grain, vignette or etched pattern.
float3 roomCanvas(float2 q)
{
    float2 p = q + float2(960,540);
    float2 uv = q / float2(1070,760);
    float vignette = saturate(1-dot(uv,uv));
    float grainLayer = grain(floor(p)) + cloud(p/2.4) - 1;
    return (3.6 + 2.8*vignette + 3.7*grainLayer + 4*(cloud(p/30)-0.5))/255;
}

// 1 where a pixel shows the backdrop, 0 on the figure, as the game drew them: the far wall has no surface (depth
// 0); the floor and the figure are told apart by the figure bit (0x40) of the stencil, set as each surface is drawn.
float backdropAt(float2 pos)
{
    if (depthAt(pos) <= 0)
        return 1;
    uint w, h, fw, fh;
    sceneDepth.GetDimensions(w, h);
    frame.GetDimensions(fw, fh);
    uint stencil = sceneStencil.Load(int3(pos * float2(w,h) / float2(fw,fh), 0)).g;
    return (stencil & 0x40) != 0 ? 0 : 1;
}

float3 selectionBackdrop(float2 q, float3 d, bool creation, float groundMask);

// Relative reversed-depth slope toward the shaft. Prefer the smaller
// one-sided difference to avoid treating the far wall as a helmet normal.
float shaftFacing(float2 pos)
{
    float z = max(depthAt(pos), 1e-7);
    float2 ray = normalize(float2(-0.36, -1)) * emblemBox.z;
    float a = (depthAt(pos + ray * 3) - z) / z;
    float b = (z - depthAt(pos - ray * 3)) / z;
    float slope = abs(a) < abs(b) ? a : b;
    float facing = 1.22 - 1.06 * smoothstep(-0.005, 0.003, slope);
    // A closer lip above a recessed surface screens the extra warm light.
    float shadow = 0;
    [unroll] for (int i = 1; i <= 4; ++i)
    {
        float t = 3.0 * i * i;
        float rise = depthAt(pos + ray * t) / z - 1;
        shadow = max(shadow, smoothstep(0.005 + t * 0.0009, 0.028 + t * 0.0016, rise));
    }
    return facing * (1 - 0.8 * shadow);
}
// Estimate a view-space normal from reversed depth. Drop samples across
// folds and silhouette breaks instead of reflecting the far wall.
float beamSlope(float2 pos, float2 axis, float z)
{
    float a = (depthAt(pos + axis) - z) / z;
    float b = (z - depthAt(pos - axis)) / z;
    float delta = abs(a) < abs(b) ? a : b;
    return lerp(delta, 0.5*(a+b), 1-smoothstep(0.001,0.008,abs(a-b)));
}

float2 beamResponse(float2 pos, float2 p)
{
    float z = max(depthAt(pos), 1e-7);
    float stepSize = max(1, 3*emblemBox.z);
    float2 slope = float2(beamSlope(pos,float2(stepSize,0),z),
                          beamSlope(pos,float2(0,stepSize),z));
    float3 n = normalize(float3(-slope * (820*emblemBox.z/stepSize), 1));
    float3 lightDir = normalize(float3(-0.36,-1,0.58));
    float3 h = normalize(lightDir + float3(0,0,1));
    float nh = saturate(dot(n,h));
    float broad = saturate(dot(n,lightDir));
    float unused;
    float u = shaftAcross(p);
    float incoming = shaft(p, unused) + 0.62*exp2(-0.55*u*u)*(1-smoothstep(120,920,p.y));
    float visibility = saturate(shaftFacing(pos));
    return incoming * visibility * float2(broad, pow(nh,36));
}

// Character creation's room is lit as a white room: its ambient light and reflections come from it, so the figure
// looked evenly lit and pasted on the dark backdrop. On the figure the game's ambient light is scaled down to the
// dark room's, and up again where the shaft falls on it, warm like the shaft; its own lights (the key light turned
// to the shaft's side) then shape it. Elsewhere it is left alone.
float3 creationAmbient(float2 pos, float2 q, bool specular)
{
    if (backdropAt(pos) > 0.5)
        return 1;
    float2 p = q + float2(960,540);
    float u = shaftAcross(p);
    float beam = exp2(-0.9*u*u) * (1-smoothstep(120,1080,p.y));
    float facing = shaftFacing(pos);
    float3 warm = facing * beam * float3(1,0.92,0.78);
    // A continuous penumbra in scene coordinates. Counting silhouette samples on
    // each row made the shading jump whenever a gun or limb entered that row.
    float side = lerp(1.95, 0.32, smoothstep(255, 590, p.x - 0.055 * (p.y - 360)));
    // Keep the narrow reflection on the game's specular target. The wider
    // response follows cloth folds on the diffuse target.
    float2 response = beamResponse(pos,p);
    float3 tint = float3(1,0.94,0.83);
    if (specular)
        return side * (0.42 + 0.9 * warm) + 4.2 * response.y * tint;
    // Use the animated shaft for diffuse light without projecting airborne dust.
    float unusedDust;
    float incident = shaft(p, unusedDust);
    return side * (0.72 + 0.88 * warm + 0.72 * facing * incident * tint) + 0.65 * response.x * tint;
}

// Character creation's dark backdrop, from the scene as it was before the interface drew
// over it: the wall and the floor take the selector's dark marble, the figure keeps its
// colours. Drawn into the frame before the interface (mode 3, frame = scene), so the
// shields, the class symbol, the text and the cursor are drawn over it by the game and
// keep their edges; their colours are changed as they are drawn. Anything that differs from
// the scene copy is kept as it is.
float3 sceneAt(float2 pos)
{
    uint fw, fh, sw, sh;
    frame.GetDimensions(fw, fh);
    sceneColor.GetDimensions(sw, sh);
    return sceneColor.Load(int3(pos * float2(sw, sh) / float2(fw, fh), 0)).rgb;
}

float sceneLum(float2 pos)
{
    return dot(sceneAt(pos), float3(0.3,0.59,0.11));
}

// The light wall behind a pixel, without the light the figure gives off: the brightest grey wall around it, on two
// rings (wider than the Warlock's orb), so the wall's own shading never reads as light. Grey: the room is neutral and
// that light is coloured. Raw when none is found.
float3 wallBehind(float2 pos, float3 raw)
{
    float3 best = raw;
    float bestLum = -1;
    uint fw, fh;
    frame.GetDimensions(fw, fh);
    float2 size = float2(fw, fh);
    [unroll] for (int ring = 0; ring < 2; ++ring)
    {
        float radius = ring == 0 ? 90.0 : 170.0;
        [unroll] for (int k = 0; k < 8; ++k)
        {
            float angle = (k + 0.5 * ring) * 0.785398;
            float2 at = pos + radius * float2(cos(angle), sin(angle));
            if (any(at < 0) || any(at >= size))
                continue;
            float3 c = sceneAt(at);
            float chroma = max(c.r, max(c.g, c.b)) - min(c.r, min(c.g, c.b));
            float lum = dot(c, float3(0.3,0.59,0.11));
            if (backdropAt(at) > 0.5 && chroma < 0.03 && lum > bestLum)
            {
                best = c;
                bestLum = lum;
            }
        }
    }
    return best;
}

// Light the figure gives off over the wall (the Warlock's orb and its sparks, effects that write no depth): added to
// the light wall by the game, so it is what the pixel has above that wall. Its colour alone (above the pixel's grey)
// keeps saturated light that clipped on the white wall; its excess over the wall keeps the orb's white-hot core; and
// the gaps between sparks, which only showed the wall, take part of the light around them so the orb stays whole.
float3 wallGlow(float2 pos, float3 raw)
{
    float3 wall = wallBehind(pos, raw);
    float low = min(raw.r, min(raw.g, raw.b));
    float chroma = max(raw.r, max(raw.g, raw.b)) - low;
    float3 colour = (raw - low) * 1.8 * smoothstep(0.03, 0.09, chroma);
    float3 excess = max(raw - wall, 0);
    float3 glow = max(colour, excess * 3.0 * smoothstep(0.06, 0.18, dot(excess, float3(0.3,0.59,0.11))));
    float3 around = 0;
    [unroll] for (int k = 0; k < 8; ++k)
    {
        float angle = k * 0.785398;
        float2 at = pos + 3 * float2(cos(angle), sin(angle));
        if (backdropAt(at) < 0.5)
            continue;
        float3 c = sceneAt(at);
        float cLow = min(c.r, min(c.g, c.b));
        float cChroma = max(c.r, max(c.g, c.b)) - cLow;
        float3 e = max(c - wall, 0);
        around = max(around, max((c - cLow) * 1.8 * smoothstep(0.03, 0.09, cChroma),
                                 e * 3.0 * smoothstep(0.06, 0.18, dot(e, float3(0.3,0.59,0.11)))));
    }
    return max(glow, 0.6 * around);
}

// wallDark: the game drew the room dark (select_key_light scales its light as it is drawn), with the figure's light,
// glow and bloom over it; the wall is kept as drawn, and the edges, mixed with the dark wall, need no unmixing.
float3 creationOverlay(float2 pos, float2 q, float3 d, bool wallDark)
{
    const float3 raw = sceneAt(pos);
    float backdrop = backdropAt(pos);
    // The game anti-aliases the silhouette against the white wall, so a pixel at the edge is part figure and part
    // wall: c = a F + (1 - a) W. With the wall W just outside the edge and the figure F just inside, its coverage a
    // is recovered, and only the wall's part is replaced by the backdrop. The edge stays soft, with no white in it.
    float3 wall = raw;
    float cover = 1 - backdrop;
    float2 dir = float2(backdropAt(pos + float2(1,0)) - backdropAt(pos - float2(1,0)),
                        backdropAt(pos + float2(0,1)) - backdropAt(pos - float2(0,1)))
               + 0.5 * float2(backdropAt(pos + float2(2,0)) - backdropAt(pos - float2(2,0)),
                              backdropAt(pos + float2(0,2)) - backdropAt(pos - float2(0,2)));
    [branch] if (!wallDark && dot(dir, dir) > 0)
    {
        dir = normalize(dir);
        float2 outside = pos + dir * 3;
        float2 inside = pos - dir * 3;
        float3 w = sceneAt(outside);
        float3 f = sceneAt(inside);
        float3 wf = w - f;
        float spread = dot(wf, wf);
        if (spread > 0.004 && backdropAt(outside) > 0.5 && backdropAt(inside) < 0.5)
        {
            wall = w;
            cover = saturate(dot(w - raw, wf) / spread);
        }
    }
    // The figure's own colour at this pixel, without the wall's part.
    float3 s = cover > 0.02 ? saturate((raw - (1 - cover) * wall) / cover) : raw;
    // The filters below are for the white room's reflections, which are grey; coloured light on the figure (the
    // Warlock's energy and its glow on the armour) is left alone.
    float sChroma = max(s.r, max(s.g, s.b)) - min(s.r, min(s.g, s.b));
    [branch] if (cover > 0.02 && sChroma < 0.12)
    {
        float lum = dot(s, float3(0.3,0.59,0.11));
        // Sparkles: the armour's bevels catch the bright room in single pixels, which flicker as white specks and
        // dashes on the dark figure. A pixel far brighter than its neighbours along both axes (a speck, or a line one
        // pixel thin) is brought down near them; edges and bright areas, bright on one side at least, are kept.
        float across = min(max(sceneLum(pos + float2(1,0)), sceneLum(pos - float2(1,0))),
                           max(sceneLum(pos + float2(0,1)), sceneLum(pos - float2(0,1))));
        float limit = 1.6 * across + 0.003;
        if (backdrop < 0.5 && lum > limit)
        {
            s *= limit / lum;
            lum = limit;
        }
        // The white room lit the silhouette's grazing faces to a band a few pixels wide, brighter than the armour
        // just inside it; on the dark backdrop that band reads as a glowing cut-out outline. Near the edge, the
        // figure is held close to its colour a few pixels further in.
        float2 rim = float2(backdropAt(pos + float2(4,0)) - backdropAt(pos - float2(4,0)),
                            backdropAt(pos + float2(0,4)) - backdropAt(pos - float2(0,4)))
                   + float2(backdropAt(pos + float2(2,0)) - backdropAt(pos - float2(2,0)),
                            backdropAt(pos + float2(0,2)) - backdropAt(pos - float2(0,2)));
        [branch] if (dot(rim, rim) > 0)
        {
            float2 deeper = pos - normalize(rim) * 7;
            if (backdropAt(deeper) < 0.5)
            {
                float rimLimit = 1.25 * sceneLum(deeper) + 0.02;
                if (lum > rimLimit)
                    s *= lerp(1, rimLimit / lum, 0.75);
            }
        }
    }
    // Dark metal has little room light to multiply. Reflect the broad shaft
    // after edge cleanup, using the same depth slope and lip shadow as ambient.
    float2 crownPos = q + float2(960,540);
    float upper = 1 - smoothstep(105, 255, crownPos.y);
    [branch] if (wallDark && cover > 0 && upper > 0)
    {
        float dustUnused;
        float direct = shaft(crownPos, dustUnused);
        float across = shaftAcross(crownPos);
        float incident = upper * (0.74 * exp2(-0.52 * across * across) + 0.6 * direct);
        float facing = saturate(shaftFacing(pos));
        float3 headroom = saturate(1 - s);
        float2 response = beamResponse(pos,crownPos);
        float3 tint = float3(1,0.94,0.83);
        float soft = incident * (0.012 + 0.19*facing + 0.25*facing*facing);
        s += headroom * headroom * tint * (soft + 0.19*upper*response.x);
        // A nearly black visor has little environment light to multiply.
        // Roll off the glint smoothly as the available range shrinks.
        s += saturate(1-s) * tint * (1-exp2(-1.7*upper*response.y));
    }
    float3 base = s;
    float masked = backdrop;
    backdrop = 1 - cover;
    // Replace both planes with a single dark canvas. Only the luminous
    // effects from the room survive, including the white core of the orb.
    [branch] if (backdrop > 0)
    {
        float high = max(raw.r,max(raw.g,raw.b));
        float low = min(raw.r,min(raw.g,raw.b));
        float energy = max(smoothstep(0.018,0.075,high-low), smoothstep(0.075,0.23,high));
        // The dark room still draws spotlights on its floor. Only keep
        // depthless glow above the floor, fading before the native pools.
        energy *= 1 - smoothstep(530,690,crownPos.y);
        float3 canvas = roomCanvas(q);
        if (!wallDark) energy = 0;
        base = lerp(lerp(canvas,raw,energy),s,cover);
    }
    base = selectionBackdrop(q, base, true, backdrop);
    // Light the figure gives off over the wall (the Warlock's energy, effects that write no depth) would read as wall
    // and be dimmed away at the silhouette. The light wall is grey (chroma under 0.03), so the colour it carries is
    // that light: it is added back over the dark wall.
    // At the silhouette the colour is the figure's own, already put back by the unmixing above.
    float nearFigure = dot(dir, dir) > 0 ? 1 : 0;
    [branch] if (masked > 0.5 && !wallDark)
        base += backdrop * (1 - nearFigure) * wallGlow(pos, raw);
    // Where the frame differs from the scene, the interface was drawn over it and is kept.
    float3 diff = abs(d - raw);
    return lerp(base, d, smoothstep(0.008, 0.03, max(diff.r, max(diff.g, diff.b))));
}

// creation: character creation, whose own layout has no name, list or footer to
// work around. ground: where the etched ground may show (the backdrop, not a figure).
float3 selectionBackdrop(float2 q, float3 d, bool creation, float groundMask)
{
    float3 c = d * 255;
    float high = max(c.r, max(c.g, c.b));
    float chroma = high - min(c.r, min(c.g, c.b));
    if (!creation && q.y > 460 && (q.x < -580 || q.x > 455))
        return d;
    if (!creation && q.x > 180 && q.x < 690 && q.y > -304 && q.y < -185 && chroma < 4)
    {
        // Increase contrast on the native player name and its rules.
        float name = smoothstep(30, 92, high) * (1 - smoothstep(120, 170, high));
        return d * (1 + 0.72 * name);
    }
    // Use the same centred 1080p coordinates as the native selection layout.
    float2 p = q + float2(960,540);
    float cycle = emblem.w;
    float angle = 6.283185 * cycle;
    float u = shaftAcross(p);
    float motes = 0;
    float beam = shaft(p, motes);
    // The SDR frame already includes cast shadows. Compress highlights on
    // the fill side while keeping dark folds and the charcoal crests intact.
    float3 lit = d;
    // The creation camera centres the shoulders about 110 canvas pixels
    // further left. Keep the shaft anchored to the room in both views.
    float2 actor = p + (creation ? float2(110, 0) : float2(0, 0));
    [branch] if (creation ? groundMask < 1 : (p.x > 310 && p.x < 815 && p.y > 0 && p.y < 1010))
    {
        float bounds = smoothstep(310,420,p.x) * (1-smoothstep(715,815,p.x))
                     * smoothstep(0,45,p.y) * (1-smoothstep(905,1010,p.y));
        // Preserve the hand effect without exposing the entire far shoulder.
        float2 halo = (actor - float2(710,258)) / float2(110,113);
        float spark = 1-smoothstep(0.38,1.05,dot(halo,halo));
        float surface = (creation ? 1-groundMask : bounds) * (1-spark) * smoothstep(43,96,high);
        float side = smoothstep(478,640,actor.x + 0.026*(p.y-250));
        float key = exp2(-0.27*u*u) * (1-side) * (0.9+0.1*sin(5*angle));
        float shade = side * (0.44 + 0.16*saturate(high/255));
        if (creation) shade *= 0.35; // The rig already attenuates the fill lights.
        if (creation)
        {
            // Match the brighter selector exposure on the illuminated side.
            float exposure = (1-groundMask) * (1-spark) * (1-side) * exp2(-0.25*u*u);
            // Spend only the remaining highlight range. Adding a fixed fraction
            // of white clipped the Hunter hood and Titan plates before the key.
            float3 lift = exposure * d * (0.32 + 0.53*(1-d)) * float3(0.90,0.95,1.0);
            lit += lift * (1-d) / max(1-d + lift, 0.001);
        }
        lit += surface * (float3(1,0.91,0.77) * key * d * (1-lit) - shade * d);
    }
    float2 foot = (q - float2(-206,485)) / float2(720,480);
    float floorLight = saturate(1 - dot(foot,foot));
    float3 veil = float3(1,0.94,0.84) * (80 * beam + 38 * motes + 8 * floorLight * floorLight);
    veil *= groundMask;
    float ground = (1 - smoothstep(12, 45, high)) * (1 - smoothstep(2, 14, chroma)) * groundMask;
    // Selection is already composited. Keep chromatic effects, crests, UI and
    // dark cloth, replacing only neutral room pixels outside the silhouette.
    if (!creation)
    {
        float body = smoothstep(235,370,p.x) * (1-smoothstep(675,770,p.x))
                   * smoothstep(0,78,p.y) * (1-smoothstep(925,1020,p.y));
        float room = (1-body) * (1-smoothstep(12,24,high)) * (1-smoothstep(2,6,chroma));
        lit = lerp(lit, roomCanvas(q), room);
        ground = lerp(ground, 1, room);
    }
    float mottling = cloud(p / 54) * 0.65 + cloud(p / 15) * 0.35;
    float grainFine = grain(floor(p));
    float fleck = smoothstep(0.79, 0.99, cloud(p / 3.4)) * (0.3 + grainFine);
    float3 light = 1.2 + (mottling - 0.5) * 4 + (grainFine - 0.5) + fleck * (4 + 5 * beam);

    // Thin etched compass, nested lozenges and horizontal registration lines.
    float r = length(q);
    float diamond = abs(q.x) + abs(q.y);
    float etching = stroke(r - 274) * 8 + stroke(r - 53) * 5;
    etching += stroke((diamond - 122) * 0.707) * 10;
    etching += stroke((diamond - 276) * 0.707) * 4;
    etching += stroke((abs(q.x) + abs(q.y - 278) - 274) * 0.707) * 6;
    etching += stroke((abs(q.x) + abs(q.y - 278) - 366) * 0.707) * 4;
    etching += stroke(abs(q.y) - 415) * 4;
    etching += stroke(length(q - float2(0,54)) - 26) * 7;
    float2 meshUV = float2(q.x + q.y * 0.577, q.x - q.y * 0.577);
    float2 lines = abs(frac(meshUV / 27) - 0.5);
    float mesh = min(lines.x, lines.y);
    etching += stroke(mesh * 27) * 2 * smoothstep(490, 880, abs(q.x));
    light += etching * (0.6 + 0.85 * mottling);
    float listFade = max(smoothstep(171,202,abs(q.y - 26)),1-smoothstep(65,110,q.x));
    float footerFade = max(1-smoothstep(426,460,q.y), 1-smoothstep(465,510,abs(q.x+55)));
    return saturate(lit + listFade * footerFade * ((1-lit) * veil + ground * light) / 255);
}

// The native exit prompt has a teal rule spanning the menu at y = 420..427.
// Sample the unmodified frame so mouse, keyboard and controller dismissal
// all restore the ornaments on the first frame without the prompt.
float exitRule(float x)
{
    float2 at = emblemBox.xy + float2(x,-116) * emblemBox.z;
    float3 c = frame.Load(int3(at,0)).rgb;
    return (c.g - c.r > 0.07 && c.b >= c.g && c.b - c.g < 0.12) ? 1 : 0;
}

bool exitPrompt()
{
    return exitRule(-850) + exitRule(-120) + exitRule(850) >= 2;
}

// Boost only the faint tint of the native hover watermark on neutral fabric.
float3 classBannerHover(float2 q, float3 d)
{
    bool titan = abs(q.x - 140) < 98;
    if ((!titan && abs(q.x - 400) >= 98) || abs(q.y + 196) >= 156)
        return d;

    float3 rgb = d * 255;
    float tint = titan ? rgb.r - rgb.g : rgb.b - rgb.r;
    float deviation = titan ? abs(rgb.g - rgb.b) : abs(rgb.r + rgb.b - 2 * rgb.g);
    float weight = smoothstep(48, 64, rgb.g) * (1 - smoothstep(102, 118, rgb.g))
                 * (1 - smoothstep(2, 5, deviation));
    weight *= titan ? smoothstep(1, 5, tint) * (1 - smoothstep(7, 13, tint))
                    : smoothstep(2, 9, tint) * (1 - smoothstep(12, 19, tint));
    return d + weight * (titan ? float3(15, -3, -3) : float3(-3, 3, 9)) / 255;
}

float4 main(PS_INPUT input) : SV_Target
{
    float3 d = frame.Load(int3(input.pos.xy, 0)).rgb;
    if (emblem.z > 0.0)
    {
        float2 q = (input.pos.xy - emblemBox.xy) / emblemBox.z;
        // Mode 3: character creation's backdrop, drawn under its interface. The light-wall test is not needed (the
        // caller knows it is creation) and must not run: some poses (the Hunter's knife throw) darken the corners it
        // samples, which left the white wall undimmed for those frames. No dialog is in the scene yet either.
        if (emblemTint.w > 2.5 && emblemTint.w < 3.5)
            return float4(lerp(d, creationOverlay(input.pos.xy, q, d, emblemTint.w > 3.1), emblemBox.w), 1);
        // Modes 5 and 6: character creation's ambient light, diffuse and specular, multiplied into the game's
        // (frame = depth).
        if (emblemTint.w > 4.5)
            return float4(creationAmbient(input.pos.xy, q, emblemTint.w > 5.5), 1);
        // The game's neutral transition veil crosses both menus. Measure it
        // outside the cards, figure, shaft, footer and central exit dialog.
        // Bypass name/armor enhancement before it turns grey into rectangles.
        float3 edgeA = frame.Load(int3(emblemBox.xy + float2(775,-370)*emblemBox.z,0)).rgb;
        float3 edgeB = frame.Load(int3(emblemBox.xy + float2(790,290)*emblemBox.z,0)).rgb;
        float3 edgeC = frame.Load(int3(emblemBox.xy + float2(-40,-350)*emblemBox.z,0)).rgb;
        float3 veil = min(edgeA,min(edgeB,edgeC));
        float level = min(veil.r,min(veil.g,veil.b));
        float spread = max(veil.r,max(veil.g,veil.b))-level;
        [branch] if (level > 0.065 && level < 0.52 && spread < 0.055)
        {
            float fade = smoothstep(0.065,0.105,level);
            return float4(max(d - fade * (level - 0.025), 0), 1);
        }
        // Leave the entire dialog untouched and suppress all three badges,
        // including the bottom badge that extends below the dialog.
        [branch] if (abs(q.y) <= 122 || (q.x > 110 && abs(q.y - 26) <= 171))
        {
            if (exitPrompt()) return float4(d, 1);
        }
        // Mode 4: character creation's backdrop was drawn before its interface; the frame is done.
        if (emblemTint.w > 3.5)
            return float4(classBannerHover(q, d), 1);
        if (brightBackdrop())
        {
            // Without the figure mask (no light turn, or not creation's class choice), the shaft over the game's light
            // backdrop.
            return float4(lerp(d, creationLight(q, d), emblemBox.w), 1);
        }
        if (q.x > 110 && abs(q.y - 26) <= 171)
            return float4(lerp(d, slotOrnament(q, d), emblemBox.w), 1);
        return float4(lerp(d, selectionBackdrop(q, d, false, 1), emblemBox.w), 1);
    }
    float luma = dot(d, float3(0.299, 0.587, 0.114));
    float strength = input.col.r;
    float phase = input.col.g;
    float gain = input.col.b;
    float lineStart = lerp(%.3f, %.3f, phase);
    float lineFull = lerp(%.3f, %.3f, phase);
    float invert = smoothstep(lineStart, lineFull, luma);
    float3 wash = float3(%.4f, %.4f, %.4f) * (1.0 - luma);
    float3 darkPart = lerp(d, wash, gain);
    float3 inverted = (1.0 - d) * float3(%.4f, %.4f, %.4f) * lerp(1.0, %.3f, phase);
    float3 shaped = lerp(darkPart, inverted, invert);
    float3 outColour = lerp(d, shaped, strength) * input.col.a;
    if (emblem.x > 0.0 && input.pos.x > emblemBox.x && input.pos.x < emblemBox.z
        && input.pos.y > emblemBox.y && input.pos.y < emblemBox.w)
    {
        // The loading emblem: neutral dark pixels off the marble's hue line take the boot tint's hue.
        // abs(): off the hue line either way, so the rule holds for a warm tint (red above blue) as for Dawn's blue.
        float neutral = smoothstep(emblemRamp.x, emblemRamp.y, abs(d.r - emblem.y * d.b));
        float dark = 1.0 - smoothstep(emblemRamp.z, emblemRamp.z + 0.1, luma);
        float3 tinted = luma * emblemTint.rgb * emblemRamp.w;
        outColour = lerp(outColour, tinted, neutral * dark * emblem.x);
    }
    return float4(outColour, 1.0);
}
)";

/** Where the layer is in the boot. */
enum class Phase : int {
    /** Before the dissolve: the boot screens are inverted. */
    boot,
    /** The dissolve or the title-screen state has been seen: the title is looked for, then the effect fades. */
    closing,
    /** The title has been seen: armed for the bright screens behind Enter (the loading screen before character
     * select), dark frames untouched, until the client leaves the menus. */
    menus,
    /** Over for this process. */
    done,
};

/** How the sampled texels are decoded. */
enum class Layout {
    unsupported,
    rgba8,
    bgra8,
    rgb10a2,
    rgba16Unorm,
    rgba16Float,
    rgba32Float,
};

/** What the sampled texels said about one frame. */
struct Reading {
    float mean{};
    float darkest{};
    /** Share of texels darker than kBlobSample. */
    float blobShare{};
    /** Share of texels brighter than kBrightSample. */
    float brightShare{};
    /** Share of texels whose channels differ by more than kSaturatedTexel (coloured UI, the icon). */
    float saturatedShare{};
    /** Diagnostic: the alpha channel of the sampled texels. */
    float alphaMin{1.0F};
    float alphaMax{};
    float alphaMean{};
};

/** The numbers the shader takes for one frame in the quad's vertex colour. */
struct Controls {
    float strength{1.0F};
    float phaseLine{};
    float washGain{};
    /** Multiplies the output: 1 leaves it, less darkens a crossfade frame (kTargetLuma). */
    float dim{1.0F};
    /** The emblem rule's strength (0..1), in the constant buffer. */
    float emblem{};
};

/** The emblem rule's constant buffer. Sixteen-byte rows, as a constant buffer wants. */
struct alignas(16) EmblemParams {
    float strength, ratio, selection, lightCycle;
    float chromaLow, chromaHigh, lumaCap, gain;
    float left, top, right, bottom;
    float tintRed, tintGreen, tintBlue, sceneDepth;
};
static_assert(sizeof(EmblemParams) % 16 == 0, "constant buffers are sized in 16-byte rows");

std::atomic<int> g_phase{static_cast<int>(Phase::boot)};
/** Blend state that writes 1 - dest for a white source (the fallback). */
ID3D11BlendState* g_invertBlend{};
/** Blend state that writes the source as it is (the shader pass). */
ID3D11BlendState* g_opaqueBlend{};
/** One row of sample texels in the back buffer's own format. */
ID3D11Texture2D* g_staging{};
DXGI_FORMAT g_stagingFormat{DXGI_FORMAT_UNKNOWN};
/** The shader, compiled once per device. */
ID3D11PixelShader* g_shader{};
bool g_shaderTried{};
/** The emblem rule's parameters, updated every drawn frame. */
ID3D11Buffer* g_params{};
/** A copy of the back buffer the shader reads, remade when the back buffer changes. */
ID3D11Texture2D* g_frameCopy{};
ID3D11ShaderResourceView* g_frameView{};
/** This frame's scene depth view (owned by select_key_light), or null. */
ID3D11ShaderResourceView* g_sceneDepth{};
/** This frame's scene before the interface (owned by select_key_light), or null. */
ID3D11ShaderResourceView* g_sceneColor{};
/** The scene stencil, read with the depth (owned by select_key_light), or null. */
ID3D11ShaderResourceView* g_sceneStencil{};
/**
 * Character creation's backdrop pass, drawn by the game's thread in the middle of its frame (draw_backdrop()):
 * a full-screen triangle, its own states, and the last selection frame's parameters in mode 3.
 */
ID3D11VertexShader* g_backdropVertex{};
bool g_backdropTried{};
ID3D11Buffer* g_backdropParams{};
ID3D11RasterizerState* g_backdropRaster{};
ID3D11DepthStencilState* g_backdropDepth{};
/** Character creation's ambient light pass: multiplies the game's ambient light by the shader's output. */
ID3D11BlendState* g_ambientBlend{};
SRWLOCK g_selectionLock{SRWLOCK_INIT};
EmblemParams g_selectionParams{};
bool g_haveSelection{};
D3D11_TEXTURE2D_DESC g_frameCopyDesc{};
/** Tick of the first frame the layer saw, which starts the boot limit. */
ULONGLONG g_firstFrameTick{};
/** Ticks of the closing sequence: its start, the title first seen, the fade-out starting. */
ULONGLONG g_closingStartTick{};
ULONGLONG g_titleSeenTick{};
ULONGLONG g_fadeOutTick{};
/** Tick the menus phase began, which starts its limit. */
ULONGLONG g_menusTick{};
/** How long the current closing takes to move the phase line. */
ULONGLONG g_ruleInMs{kRuleInMs};
/** Frames in a row that have read as the title screen. */
unsigned g_titleFrames{};
/** Why the closing began, reported on its first frame. */
const char* g_closingReason{"state"};
bool g_started{};
bool g_reportedStart{};
/** The frame just drawn was a bright screen inverted at strength (see covering()). */
bool g_covering{};
/** The frame just drawn was inverted or dimmed (see acting()); an emblem-only draw does not count. */
bool g_acting{};
bool g_reportedSampling{};
bool g_reportedClosing{};

[[nodiscard]] Phase phase() noexcept {
    return static_cast<Phase>(g_phase.load(std::memory_order_acquire));
}

void set_phase(Phase value) noexcept {
    g_phase.store(static_cast<int>(value), std::memory_order_release);
}

/** @param object COM object we own. Released and cleared when set. */
template <typename Interface> void release_com(Interface*& object) noexcept {
    if (object != nullptr) {
        object->Release();
        object = nullptr;
    }
}

/** Ends the layer for this process and says why. */
void finish(const char* reason) noexcept {
    if (phase() == Phase::done) {
        return;
    }
    set_phase(Phase::done);
    core::log::writef(core::log::Channel::client,
                      core::log::Level::info,
                      "ev=splash_invert stage=end reason=%s result=ok",
                      reason);
}

/** The title is under the layer: from here on only bright frames (the loading screen behind Enter) are touched. */
void enter_menus(ULONGLONG now) noexcept {
    int expected = static_cast<int>(Phase::closing);
    if (g_phase.compare_exchange_strong(
            expected, static_cast<int>(Phase::menus), std::memory_order_acq_rel)) {
        g_menusTick = now;
        core::log::write(core::log::Channel::client,
                         core::log::Level::info,
                         "ev=splash_invert stage=menus result=ok");
    }
}

/** @param format Back-buffer format. @return How its texels are decoded, or unsupported. */
[[nodiscard]] Layout layout_of(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        return Layout::rgba8;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        return Layout::bgra8;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
    case DXGI_FORMAT_R10G10B10A2_UNORM:
        return Layout::rgb10a2;
    case DXGI_FORMAT_R16G16B16A16_UNORM:
        return Layout::rgba16Unorm;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
    case DXGI_FORMAT_R16G16B16A16_FLOAT:
        return Layout::rgba16Float;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
    case DXGI_FORMAT_R32G32B32A32_FLOAT:
        return Layout::rgba32Float;
    default:
        return Layout::unsupported;
    }
}

/** @param format Back-buffer format. @return The typed format a view of a typeless one reads with. */
[[nodiscard]] DXGI_FORMAT view_format(DXGI_FORMAT format) noexcept {
    switch (format) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS:
        return DXGI_FORMAT_R8G8B8A8_UNORM;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS:
        return DXGI_FORMAT_B8G8R8A8_UNORM;
    case DXGI_FORMAT_B8G8R8X8_TYPELESS:
        return DXGI_FORMAT_B8G8R8X8_UNORM;
    case DXGI_FORMAT_R10G10B10A2_TYPELESS:
        return DXGI_FORMAT_R10G10B10A2_UNORM;
    case DXGI_FORMAT_R16G16B16A16_TYPELESS:
        return DXGI_FORMAT_R16G16B16A16_FLOAT;
    case DXGI_FORMAT_R32G32B32A32_TYPELESS:
        return DXGI_FORMAT_R32G32B32A32_FLOAT;
    default:
        return format;
    }
}

/** @param layout Decoded layout. @return Bytes one texel occupies in the staging row. */
[[nodiscard]] std::size_t texel_size(Layout layout) noexcept {
    switch (layout) {
    case Layout::rgba16Unorm:
    case Layout::rgba16Float:
        return sizeof(std::uint16_t) * 4;
    case Layout::rgba32Float:
        return sizeof(float) * 4;
    default:
        return sizeof(std::uint32_t);
    }
}

/** @return True for a layout whose values are linear light rather than encoded. */
[[nodiscard]] bool linear_light(Layout layout) noexcept {
    return layout == Layout::rgba16Unorm || layout == Layout::rgba16Float
           || layout == Layout::rgba32Float;
}

template <typename Value> [[nodiscard]] Value load(const std::byte* bytes) noexcept {
    Value value{};
    std::memcpy(&value, bytes, sizeof value);
    return value;
}

/** @param half IEEE binary16 bits. @return The same value as a float. */
[[nodiscard]] float half_to_float(std::uint16_t half) noexcept {
    const std::uint32_t sign = static_cast<std::uint32_t>(half & 0x8000U) << 16;
    std::uint32_t exponent = (half >> 10) & 0x1FU;
    std::uint32_t mantissa = half & 0x3FFU;
    std::uint32_t bits = sign;
    if (exponent == 0) {
        if (mantissa != 0) {
            // Subnormal: shift the mantissa up until its leading bit is the implicit one.
            exponent = 127 - 15 + 1;
            while ((mantissa & 0x400U) == 0) {
                mantissa <<= 1;
                --exponent;
            }
            mantissa &= 0x3FFU;
            bits |= (exponent << 23) | (mantissa << 13);
        }
    } else if (exponent == 0x1FU) {
        bits |= 0x7F800000U | (mantissa << 13);
    } else {
        bits |= ((exponent + (127 - 15)) << 23) | (mantissa << 13);
    }
    float value = 0.0F;
    std::memcpy(&value, &bits, sizeof value);
    return value;
}

/** @param texel One texel in the given layout. @return Its alpha, 0..1 (diagnostic). */
[[nodiscard]] float texel_alpha(Layout layout, const std::byte* texel) noexcept {
    switch (layout) {
    case Layout::rgba8:
    case Layout::bgra8:
        return static_cast<float>(load<std::uint8_t>(texel + 3)) / kEightBitMax;
    case Layout::rgb10a2:
        return static_cast<float>(load<std::uint32_t>(texel) >> kTwoBitAlphaShift) / kTwoBitMax;
    case Layout::rgba16Unorm:
        return static_cast<float>(load<std::uint16_t>(texel + 6)) / kSixteenBitMax;
    case Layout::rgba16Float:
        return half_to_float(load<std::uint16_t>(texel + 6));
    case Layout::rgba32Float:
        return load<float>(texel + 3 * sizeof(float));
    default:
        return 0.0F;
    }
}

/** @param texel One texel in the given layout. Receives its red, green and blue (unclamped). */
void texel_channels(Layout layout, const std::byte* texel, float& red, float& green, float& blue) noexcept {
    red = 0.0F;
    green = 0.0F;
    blue = 0.0F;
    switch (layout) {
    case Layout::rgba8:
        red = static_cast<float>(load<std::uint8_t>(texel)) / kEightBitMax;
        green = static_cast<float>(load<std::uint8_t>(texel + 1)) / kEightBitMax;
        blue = static_cast<float>(load<std::uint8_t>(texel + 2)) / kEightBitMax;
        break;
    case Layout::bgra8:
        blue = static_cast<float>(load<std::uint8_t>(texel)) / kEightBitMax;
        green = static_cast<float>(load<std::uint8_t>(texel + 1)) / kEightBitMax;
        red = static_cast<float>(load<std::uint8_t>(texel + 2)) / kEightBitMax;
        break;
    case Layout::rgb10a2: {
        const std::uint32_t packed = load<std::uint32_t>(texel);
        red = static_cast<float>(packed & kTenBitMask) / kTenBitMax;
        green = static_cast<float>((packed >> kTenBitGreenShift) & kTenBitMask) / kTenBitMax;
        blue = static_cast<float>((packed >> kTenBitBlueShift) & kTenBitMask) / kTenBitMax;
        break;
    }
    case Layout::rgba16Unorm:
        red = static_cast<float>(load<std::uint16_t>(texel)) / kSixteenBitMax;
        green = static_cast<float>(load<std::uint16_t>(texel + 2)) / kSixteenBitMax;
        blue = static_cast<float>(load<std::uint16_t>(texel + 4)) / kSixteenBitMax;
        break;
    case Layout::rgba16Float:
        red = half_to_float(load<std::uint16_t>(texel));
        green = half_to_float(load<std::uint16_t>(texel + 2));
        blue = half_to_float(load<std::uint16_t>(texel + 4));
        break;
    case Layout::rgba32Float:
        red = load<float>(texel);
        green = load<float>(texel + sizeof(float));
        blue = load<float>(texel + 2 * sizeof(float));
        break;
    default:
        break;
    }
}

/** @param texel One texel in the given layout. @return Its channel mean, clamped to 0..1. */
[[nodiscard]] float texel_brightness(Layout layout, const std::byte* texel) noexcept {
    float red = 0.0F;
    float green = 0.0F;
    float blue = 0.0F;
    texel_channels(layout, texel, red, green, blue);
    const float mean = (red + green + blue) / kChannelCount;
    return std::isfinite(mean) ? std::clamp(mean, 0.0F, 1.0F) : 0.0F;
}

/** @param texel One texel in the given layout. @return True when its channels differ by more than kSaturatedTexel. */
[[nodiscard]] bool texel_saturated(Layout layout, const std::byte* texel) noexcept {
    float red = 0.0F;
    float green = 0.0F;
    float blue = 0.0F;
    texel_channels(layout, texel, red, green, blue);
    const float spread = (std::max)({red, green, blue}) - (std::min)({red, green, blue});
    return std::isfinite(spread) && spread > kSaturatedTexel;
}

/** Makes the two blend states: the fallback inversion, and a plain overwrite for the shader pass. */
[[nodiscard]] bool create_blends(ID3D11Device* device) noexcept {
    D3D11_BLEND_DESC description{};
    D3D11_RENDER_TARGET_BLEND_DESC& target = description.RenderTarget[0];
    target.BlendEnable = TRUE;
    // out = src * (1 - dest) + dest * 0, and the quad's src is 1, so out = 1 - dest.
    target.SrcBlend = D3D11_BLEND_INV_DEST_COLOR;
    target.DestBlend = D3D11_BLEND_ZERO;
    target.BlendOp = D3D11_BLEND_OP_ADD;
    // Alpha is left as the game wrote it.
    target.SrcBlendAlpha = D3D11_BLEND_ZERO;
    target.DestBlendAlpha = D3D11_BLEND_ONE;
    target.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    target.RenderTargetWriteMask =
        D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    if (FAILED(device->CreateBlendState(&description, &g_invertBlend)) || g_invertBlend == nullptr) {
        return false;
    }
    D3D11_BLEND_DESC opaque{};
    D3D11_RENDER_TARGET_BLEND_DESC& overwrite = opaque.RenderTarget[0];
    overwrite.BlendEnable = FALSE;
    overwrite.RenderTargetWriteMask =
        D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
    return SUCCEEDED(device->CreateBlendState(&opaque, &g_opaqueBlend)) && g_opaqueBlend != nullptr;
}

/** Compiles the shader once; a failure is reported once and leaves the shader null. */
void create_shader(ID3D11Device* device) noexcept {
    if (g_shaderTried) {
        return;
    }
    g_shaderTried = true;
    std::array<char, kShaderSourceCapacity> source{};
    const int written = std::snprintf(source.data(),
                                      source.size(),
                                      kShaderTemplate,
                                      static_cast<unsigned>(kFrameSlot),
                                      static_cast<unsigned>(kDepthSlot),
                                      static_cast<unsigned>(kSceneSlot),
                                      static_cast<unsigned>(kStencilSlot),
                                      static_cast<double>(kBootLineStart),
                                      static_cast<double>(kClosingLineStart),
                                      static_cast<double>(kBootLineFull),
                                      static_cast<double>(kClosingLineFull),
                                      static_cast<double>(kLogoRed * kWashGain),
                                      static_cast<double>(kLogoGreen * kWashGain),
                                      static_cast<double>(kLogoBlue * kWashGain),
                                      static_cast<double>(kBootTintRed * kBootGain),
                                      static_cast<double>(kBootTintGreen * kBootGain),
                                      static_cast<double>(kBootTintBlue * kBootGain),
                                      static_cast<double>(kClosingInvertedGain));
    if (written <= 0 || static_cast<std::size_t>(written) >= source.size()) {
        core::log::write(core::log::Channel::client,
                         core::log::Level::warn,
                         "ev=splash_invert stage=shader result=fail reason=source");
        return;
    }
    ID3DBlob* code = nullptr;
    ID3DBlob* messages = nullptr;
    const HRESULT compiled = D3DCompile(source.data(),
                                        static_cast<std::size_t>(written),
                                        "rising_splash_invert",
                                        nullptr,
                                        nullptr,
                                        "main",
                                        "ps_4_0",
                                        0,
                                        0,
                                        &code,
                                        &messages);
    if (FAILED(compiled) || code == nullptr) {
        const char* text = messages != nullptr ? static_cast<const char*>(messages->GetBufferPointer()) : "";
        core::log::writef(core::log::Channel::client,
                          core::log::Level::warn,
                          "ev=splash_invert stage=shader result=fail reason=compile message=%.*s",
                          kCompilerMessageLimit,
                          text);
    } else if (FAILED(device->CreatePixelShader(
                   code->GetBufferPointer(), code->GetBufferSize(), nullptr, &g_shader))
               || g_shader == nullptr) {
        g_shader = nullptr;
        core::log::write(core::log::Channel::client,
                         core::log::Level::warn,
                         "ev=splash_invert stage=shader result=fail reason=create");
    } else {
        core::log::write(core::log::Channel::client,
                         core::log::Level::info,
                         "ev=splash_invert stage=shader result=ok");
    }
    release_com(messages);
    release_com(code);
}

/** Makes the constant buffer the emblem rule's parameters travel in. */
[[nodiscard]] bool ensure_params(ID3D11Device* device) noexcept {
    if (g_params != nullptr) {
        return true;
    }
    D3D11_BUFFER_DESC description{};
    description.ByteWidth = sizeof(EmblemParams);
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    if (FAILED(device->CreateBuffer(&description, nullptr, &g_params)) || g_params == nullptr) {
        g_params = nullptr;
        return false;
    }
    return true;
}

/** @return The emblem rule's constant buffer contents for this frame. */
[[nodiscard]] EmblemParams emblem_params(const D3D11_TEXTURE2D_DESC& shape, float strength) noexcept {
    EmblemParams params{};
    params.strength = strength;
    params.ratio = kBootTintRed / kBootTintBlue;
    params.chromaLow = kEmblemChromaLow;
    params.chromaHigh = kEmblemChromaHigh;
    params.lumaCap = kEmblemLumaCap;
    params.gain = kEmblemGain;
    params.left = kEmblemLeft * static_cast<float>(shape.Width);
    params.top = kEmblemTop * static_cast<float>(shape.Height);
    params.right = kEmblemRight * static_cast<float>(shape.Width);
    params.bottom = kEmblemBottom * static_cast<float>(shape.Height);
    params.tintRed = kBootTintRed / kTintLuma;
    params.tintGreen = kBootTintGreen / kTintLuma;
    params.tintBlue = kBootTintBlue / kTintLuma;
    return params;
}

/** Keeps one staging row in the back buffer's format, remade when the format changes. */
[[nodiscard]] bool ensure_staging(ID3D11Device* device, DXGI_FORMAT format) noexcept {
    if (g_staging != nullptr && g_stagingFormat == format) {
        return true;
    }
    release_com(g_staging);
    D3D11_TEXTURE2D_DESC description{};
    description.Width = kSampleCount;
    description.Height = 1;
    description.MipLevels = kSingleLevel;
    description.ArraySize = kSingleLevel;
    description.Format = format;
    description.SampleDesc.Count = kSingleSample;
    description.Usage = D3D11_USAGE_STAGING;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &g_staging)) || g_staging == nullptr) {
        g_staging = nullptr;
        return false;
    }
    g_stagingFormat = format;
    return true;
}

/** Keeps a shader-readable copy of the back buffer's shape, remade when that shape changes. */
[[nodiscard]] bool ensure_frame_copy(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& shape) noexcept {
    if (g_frameCopy != nullptr && g_frameView != nullptr && g_frameCopyDesc.Width == shape.Width
        && g_frameCopyDesc.Height == shape.Height && g_frameCopyDesc.Format == shape.Format) {
        return true;
    }
    release_com(g_frameView);
    release_com(g_frameCopy);
    D3D11_TEXTURE2D_DESC description{};
    description.Width = shape.Width;
    description.Height = shape.Height;
    description.MipLevels = kSingleLevel;
    description.ArraySize = kSingleLevel;
    description.Format = shape.Format;
    description.SampleDesc.Count = kSingleSample;
    description.Usage = D3D11_USAGE_DEFAULT;
    description.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    if (FAILED(device->CreateTexture2D(&description, nullptr, &g_frameCopy)) || g_frameCopy == nullptr) {
        g_frameCopy = nullptr;
        return false;
    }
    D3D11_SHADER_RESOURCE_VIEW_DESC view{};
    view.Format = view_format(shape.Format);
    view.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    view.Texture2D.MipLevels = kSingleLevel;
    if (FAILED(device->CreateShaderResourceView(g_frameCopy, &view, &g_frameView)) || g_frameView == nullptr) {
        g_frameView = nullptr;
        release_com(g_frameCopy);
        return false;
    }
    g_frameCopyDesc = description;
    return true;
}

/**
 * Reads a grid of texels of the finished game frame and sums them up.
 * The map waits for the copies, which is a small stall the boot screens can afford; the layer
 * stops sampling once it is done.
 * @param reading Receives the mean, the darkest texel and the blob and bright shares.
 * @return False when the back buffer cannot be sampled (multisampled or an unknown format).
 */
[[nodiscard]] bool sample_frame(ID3D11Device* device,
                                ID3D11DeviceContext* context,
                                ID3D11Texture2D* backBuffer,
                                const D3D11_TEXTURE2D_DESC& shape,
                                Reading& reading) noexcept {
    const Layout layout = layout_of(shape.Format);
    bool sampled = false;
    if (layout != Layout::unsupported && shape.SampleDesc.Count == kSingleSample
        && shape.Width >= kSampleColumns && shape.Height >= kSampleRows
        && ensure_staging(device, shape.Format)) {
        for (UINT index = 0; index < kSampleCount; ++index) {
            const UINT column = index % kSampleColumns;
            const UINT row = index / kSampleColumns;
            // Cell centres of the grid, so the corners and the exact middle are both avoided.
            const UINT x = (shape.Width * (2 * column + 1)) / (2 * kSampleColumns);
            const UINT y = (shape.Height * (2 * row + 1)) / (2 * kSampleRows);
            const D3D11_BOX box{x, y, 0, x + 1, y + 1, 1};
            context->CopySubresourceRegion(g_staging, 0, index, 0, 0, backBuffer, 0, &box);
        }
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (SUCCEEDED(context->Map(g_staging, 0, D3D11_MAP_READ, 0, &mapped))) {
            if (mapped.pData != nullptr) {
                const auto* texels = static_cast<const std::byte*>(mapped.pData);
                const std::size_t stride = texel_size(layout);
                float total = 0.0F;
                float alphaTotal = 0.0F;
                float darkest = 1.0F;
                unsigned blob = 0;
                unsigned bright = 0;
                unsigned saturated = 0;
                for (UINT index = 0; index < kSampleCount; ++index) {
                    float value = texel_brightness(layout, texels + index * stride);
                    if (linear_light(layout)) {
                        // Linear light reads far darker than it looks; a square root is close
                        // to the encoded scale the thresholds were chosen on.
                        value = std::sqrt(value);
                    }
                    const float alpha = texel_alpha(layout, texels + index * stride);
                    alphaTotal += alpha;
                    reading.alphaMin = (std::min)(reading.alphaMin, alpha);
                    reading.alphaMax = (std::max)(reading.alphaMax, alpha);
                    total += value;
                    darkest = (std::min)(darkest, value);
                    blob += value < kBlobSample ? 1U : 0U;
                    bright += value > kBrightSample ? 1U : 0U;
                    saturated += texel_saturated(layout, texels + index * stride) ? 1U : 0U;
                }
                reading.mean = total / static_cast<float>(kSampleCount);
                reading.darkest = darkest;
                reading.blobShare = static_cast<float>(blob) / static_cast<float>(kSampleCount);
                reading.brightShare = static_cast<float>(bright) / static_cast<float>(kSampleCount);
                reading.saturatedShare = static_cast<float>(saturated) / static_cast<float>(kSampleCount);
                reading.alphaMean = alphaTotal / static_cast<float>(kSampleCount);
                sampled = true;
            }
            context->Unmap(g_staging, 0);
        }
    }
    if (!g_reportedSampling) {
        g_reportedSampling = true;
        core::log::writef(core::log::Channel::client,
                          sampled ? core::log::Level::info : core::log::Level::warn,
                          "ev=splash_invert stage=sample format=%u width=%u height=%u samples=%u "
                          "grid=%ux%u result=%s",
                          static_cast<unsigned>(shape.Format),
                          static_cast<unsigned>(shape.Width),
                          static_cast<unsigned>(shape.Height),
                          static_cast<unsigned>(shape.SampleDesc.Count),
                          static_cast<unsigned>(kSampleColumns),
                          static_cast<unsigned>(kSampleRows),
                          sampled ? "ok" : "unsupported");
    }
    return sampled;
}

/** Diagnostic: one line with the reading the decisions are made on (debug level). */
void trace(const char* stage, ULONGLONG elapsed, bool sampled, const Reading& reading) noexcept {
    if (!core::log::accepts(core::log::Channel::client, core::log::Level::debug)) {
        return;
    }
    core::log::writef(core::log::Channel::client,
                      core::log::Level::debug,
                      "ev=splash_invert stage=%s t=%llu sampled=%u mean=%.3f darkest=%.3f blob=%.2f "
                      "bright=%.2f alpha=%.3f/%.3f/%.3f title_frames=%u fading=%u",
                      stage,
                      static_cast<unsigned long long>(elapsed),
                      sampled ? 1U : 0U,
                      static_cast<double>(reading.mean),
                      static_cast<double>(reading.darkest),
                      static_cast<double>(reading.blobShare),
                      static_cast<double>(reading.brightShare),
                      static_cast<double>(reading.alphaMin),
                      static_cast<double>(reading.alphaMean),
                      static_cast<double>(reading.alphaMax),
                      g_titleFrames,
                      g_fadeOutTick != 0 ? 1U : 0U);
}

/** Draw callback: binds the fallback inversion blend for the quad that follows it. */
void set_invert_state(const ImDrawList* /*parent*/, const ImDrawCmd* /*command*/) noexcept {
    auto* state =
        static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (state == nullptr || state->DeviceContext == nullptr || g_invertBlend == nullptr) {
        return;
    }
    constexpr std::array<float, 4> factor{};
    state->DeviceContext->OMSetBlendState(g_invertBlend, factor.data(), kAllSamples);
}

/** Draw callback: binds the shader, the frame copy and a plain overwrite. */
void set_shader_state(const ImDrawList* /*parent*/, const ImDrawCmd* /*command*/) noexcept {
    auto* state =
        static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (state == nullptr || state->DeviceContext == nullptr || g_shader == nullptr
        || g_frameView == nullptr || g_opaqueBlend == nullptr) {
        return;
    }
    ID3D11DeviceContext* context = state->DeviceContext;
    context->PSSetShader(g_shader, nullptr, 0);
    ID3D11ShaderResourceView* views[]{g_frameView, g_sceneDepth, g_sceneColor, g_sceneStencil};
    context->PSSetShaderResources(kFrameSlot, 4, views);
    if (g_params != nullptr) {
        ID3D11Buffer* buffers[]{g_params};
        context->PSSetConstantBuffers(kParamsSlot, 1, buffers);
    }
    context->OMSetBlendState(g_opaqueBlend, nullptr, kAllSamples);
}

/** Draw callback: drops the frame copy binding, which the reset that follows does not touch. */
void clear_shader_state(const ImDrawList* /*parent*/, const ImDrawCmd* /*command*/) noexcept {
    auto* state =
        static_cast<ImGui_ImplDX11_RenderState*>(ImGui::GetPlatformIO().Renderer_RenderState);
    if (state == nullptr || state->DeviceContext == nullptr) {
        return;
    }
    ID3D11ShaderResourceView* views[]{nullptr, nullptr, nullptr, nullptr};
    state->DeviceContext->PSSetShaderResources(kFrameSlot, 4, views);
    ID3D11Buffer* buffers[]{nullptr};
    state->DeviceContext->PSSetConstantBuffers(kParamsSlot, 1, buffers);
}

/** Adds the fallback inverting quad over the whole viewport. */
void draw_inversion(const ImGuiViewport& viewport) noexcept {
    ImDrawList* background = ImGui::GetBackgroundDrawList();
    background->AddCallback(&set_invert_state, nullptr);
    background->AddRectFilled(viewport.Pos,
                              {viewport.Pos.x + viewport.Size.x, viewport.Pos.y + viewport.Size.y},
                              IM_COL32_WHITE);
    background->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

/** @return One vertex colour channel for a 0..1 control value. */
[[nodiscard]] int channel(float value) noexcept {
    return static_cast<int>(std::lround(std::clamp(value, 0.0F, 1.0F) * kColourScale));
}

/** Adds the shader quad over the whole viewport with this frame's controls in its colour. */
void draw_shader_pass(const ImGuiViewport& viewport, const Controls& controls) noexcept {
    ImDrawList* background = ImGui::GetBackgroundDrawList();
    background->AddCallback(&set_shader_state, nullptr);
    background->AddRectFilled(
        viewport.Pos,
        {viewport.Pos.x + viewport.Size.x, viewport.Pos.y + viewport.Size.y},
        IM_COL32(channel(controls.strength), channel(controls.phaseLine), channel(controls.washGain), channel(controls.dim)));
    background->AddCallback(&clear_shader_state, nullptr);
    background->AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

/** A triangle that covers the viewport, with the vertex colour and texture coordinate the shader takes. */
constexpr const char* kBackdropVertexSource = R"(
struct VS_OUTPUT { float4 pos : SV_POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };
VS_OUTPUT main(uint id : SV_VertexID)
{
    VS_OUTPUT o;
    float2 uv = float2((id << 1) & 2, id & 2);
    o.pos = float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
    o.col = float4(1, 1, 1, 1);
    o.uv = uv;
    return o;
}
)";

/** Makes the backdrop pass's own objects, once. @return True when they are ready. */
[[nodiscard]] bool ensure_backdrop(ID3D11Device* device) noexcept {
    if (g_backdropVertex != nullptr) {
        return g_backdropParams != nullptr && g_backdropRaster != nullptr && g_backdropDepth != nullptr
               && g_ambientBlend != nullptr;
    }
    if (g_backdropTried) {
        return false;
    }
    g_backdropTried = true;
    ID3DBlob* code = nullptr;
    const HRESULT compiled = D3DCompile(kBackdropVertexSource, std::strlen(kBackdropVertexSource),
                                        "solstice_creation_backdrop", nullptr, nullptr, "main", "vs_4_0", 0, 0,
                                        &code, nullptr);
    if (SUCCEEDED(compiled) && code != nullptr) {
        (void)device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr,
                                         &g_backdropVertex);
    }
    release_com(code);
    D3D11_BUFFER_DESC buffer{};
    buffer.ByteWidth = sizeof(EmblemParams);
    buffer.Usage = D3D11_USAGE_DEFAULT;
    buffer.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    (void)device->CreateBuffer(&buffer, nullptr, &g_backdropParams);
    D3D11_RASTERIZER_DESC raster{};
    raster.FillMode = D3D11_FILL_SOLID;
    raster.CullMode = D3D11_CULL_NONE;
    raster.DepthClipEnable = TRUE;
    (void)device->CreateRasterizerState(&raster, &g_backdropRaster);
    D3D11_DEPTH_STENCIL_DESC depth{};
    depth.DepthEnable = FALSE;
    depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
    depth.StencilEnable = FALSE;
    (void)device->CreateDepthStencilState(&depth, &g_backdropDepth);
    D3D11_BLEND_DESC multiply{};
    multiply.RenderTarget[0].BlendEnable = TRUE;
    multiply.RenderTarget[0].SrcBlend = D3D11_BLEND_ZERO;
    multiply.RenderTarget[0].DestBlend = D3D11_BLEND_SRC_COLOR;
    multiply.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    multiply.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    multiply.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    multiply.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    multiply.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    (void)device->CreateBlendState(&multiply, &g_ambientBlend);
    const bool ready = g_backdropVertex != nullptr && g_backdropParams != nullptr && g_backdropRaster != nullptr
                       && g_backdropDepth != nullptr && g_ambientBlend != nullptr;
    core::log::writef(core::log::Channel::client, ready ? core::log::Level::info : core::log::Level::warn,
                      "ev=splash_invert stage=creation_backdrop result=%s", ready ? "ok" : "fail");
    return ready;
}

// Reuse the frame copy and shader bindings after the title screen.
[[nodiscard]] bool draw_selection(const ImGuiViewport& viewport, ID3D11DeviceContext* context,
                                  ID3D11Texture2D* buffer, const D3D11_TEXTURE2D_DESC& shape) noexcept {
    const DXGI_FORMAT format = view_format(shape.Format);
    if (format != DXGI_FORMAT_R8G8B8A8_UNORM && format != DXGI_FORMAT_B8G8R8A8_UNORM
        && format != DXGI_FORMAT_B8G8R8X8_UNORM) {
        return false;
    }
    const float scale = (std::min)(static_cast<float>(shape.Height) / 1080.0F,
                                  static_cast<float>(shape.Width) / 1920.0F);
    if (scale <= 0.0F) {
        return false;
    }
    EmblemParams params{};
    params.selection = 1.0F;
    // Bound shader time for long sessions. All motion loops over 64 seconds.
    params.lightCycle = static_cast<float>(GetTickCount64() % 64000ULL) / 64000.0F;
    params.left = static_cast<float>(shape.Width) * 0.5F;
    params.top = static_cast<float>(shape.Height) * 0.5F;
    params.right = scale;
    params.bottom = select_light::level();
    g_sceneDepth = nullptr;
    g_sceneColor = nullptr;
    g_sceneStencil = select_key_light::scene_stencil();
    // 4: character creation's backdrop was drawn before the interface this frame (draw_backdrop()), so the frame is
    // final; 3: a creation frame with no interface at all, which is its scene: the backdrop is drawn over it here;
    // 0: anything else. Creation is only ever darkened from the game's own figure mask, never guessed here.
    const bool drawn = select_key_light::backdrop_drawn();
    ID3D11ShaderResourceView* const bareDepth = drawn ? nullptr : select_key_light::bare_creation_depth();
    if (drawn) {
        params.sceneDepth = 4.0F;
    } else if (bareDepth != nullptr && g_sceneStencil != nullptr) {
        g_sceneDepth = bareDepth;
        g_sceneColor = g_frameView;
        params.sceneDepth = 3.0F;
    } else {
        params.sceneDepth = 0.0F;
    }
    AcquireSRWLockExclusive(&g_selectionLock);
    g_selectionParams = params;
    g_selectionParams.sceneDepth = 3.0F;
    g_haveSelection = true;
    ReleaseSRWLockExclusive(&g_selectionLock);
    context->UpdateSubresource(g_params, 0, nullptr, &params, 0, 0);
    context->CopyResource(g_frameCopy, buffer);
    draw_shader_pass(viewport, Controls{});
    return true;
}

/** Starts the closing sequence, if the layer is still in its boot phase. */
void begin_closing(const char* reason, ULONGLONG ruleInMs) noexcept {
    int expected = static_cast<int>(Phase::boot);
    if (g_phase.compare_exchange_strong(
            expected, static_cast<int>(Phase::closing), std::memory_order_acq_rel)) {
        g_closingReason = reason;
        g_ruleInMs = ruleInMs;
    }
}

/**
 * Runs one frame of the closing sequence: move the phase line, look for the title, fade out.
 * @param controls This frame's shader controls, completed here.
 * @return True when something should still be drawn; false once the layer is over.
 */
[[nodiscard]] bool run_closing(ULONGLONG now, bool sampled, const Reading& reading, Controls& controls) noexcept {
    if (g_closingStartTick == 0) {
        g_closingStartTick = now;
    }
    if (!g_reportedClosing) {
        g_reportedClosing = true;
        core::log::writef(core::log::Channel::client,
                          core::log::Level::info,
                          "ev=splash_invert stage=closing reason=%s shader=%u result=ok",
                          g_closingReason,
                          g_shader != nullptr ? 1U : 0U);
    }
    const ULONGLONG elapsed = now - g_closingStartTick;
    if (elapsed <= kTraceMs) {
        trace("trace", elapsed, sampled, reading);
    }
    controls.phaseLine = g_ruleInMs == 0 ? 1.0F
                                         : (std::min)(1.0F,
                                                      static_cast<float>(elapsed)
                                                          / static_cast<float>(g_ruleInMs));
    controls.washGain = kWashBlend;
    if (g_fadeOutTick != 0) {
        const ULONGLONG fading = now - g_fadeOutTick;
        if (fading >= kFadeOutMs) {
            enter_menus(now);
            return false;
        }
        controls.strength = 1.0F - static_cast<float>(fading) / static_cast<float>(kFadeOutMs);
        return true;
    }
    bool fade = elapsed >= kClosingLimitMs;
    if (elapsed >= kHoldMs) {
        if (!sampled) {
            fade = fade || elapsed >= kBlindHoldMs;
        } else if (reading.mean > kTitleMeanMin && reading.mean <= kTitleMeanMax
                   && reading.brightShare <= kTitleBrightShare) {
            ++g_titleFrames;
            if (g_titleFrames >= kTitleFramesNeeded) {
                if (g_titleSeenTick == 0) {
                    g_titleSeenTick = now;
                }
                fade = fade || now - g_titleSeenTick >= kFadeDelayMs;
            }
        } else {
            g_titleFrames = 0;
            g_titleSeenTick = 0;
        }
    }
    if (fade) {
        g_fadeOutTick = now;
    }
    return true;
}

} // namespace

/** Adds the boot-screen layer to the current frame. */
bool draw(IDXGISwapChain* swapChain, ID3D11Device* device, ID3D11DeviceContext* context) noexcept {
    g_covering = false;
    g_acting = false;
    g_sceneDepth = nullptr;
    g_sceneColor = nullptr;
    const bool selection = select_light::selecting() && released();
    if (phase() == Phase::done && !selection) {
        return false;
    }
    if (swapChain == nullptr || device == nullptr || context == nullptr) {
        return false;
    }
    if (!core::settings::get().client.invertSplashScreens) {
        if (phase() == Phase::done) {
            return false;
        }
        set_phase(Phase::done);
        core::log::write(core::log::Channel::client,
                         core::log::Level::info,
                         "ev=splash_invert stage=setting enabled=0 result=skip");
        return false;
    }
    const ULONGLONG now = GetTickCount64();
    if (!g_started) {
        g_started = true;
        g_firstFrameTick = now;
    }
    if (!selection && phase() != Phase::menus && now - g_firstFrameTick > kBootLimitMs) {
        finish("timeout");
        return false;
    }
    if (!selection && phase() == Phase::menus && now - g_menusTick > kMenusLimitMs) {
        finish("menus_timeout");
        return false;
    }
    if (g_invertBlend == nullptr && !create_blends(device)) {
        core::log::write(core::log::Channel::client,
                         core::log::Level::warn,
                         "ev=splash_invert stage=blend result=fail");
        finish("blend_state");
        return false;
    }
    create_shader(device);
    (void)ensure_params(device);
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (viewport == nullptr) {
        return false;
    }
    ID3D11Texture2D* backBuffer = nullptr;
    if (FAILED(swapChain->GetBuffer(
            kBackBufferIndex, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backBuffer)))
        || backBuffer == nullptr) {
        return false;
    }
    D3D11_TEXTURE2D_DESC shape{};
    backBuffer->GetDesc(&shape);

    if (selection) {
        const bool drawn = g_shader != nullptr && g_params != nullptr && shape.SampleDesc.Count == kSingleSample
                           && ensure_frame_copy(device, shape) && draw_selection(*viewport, context, backBuffer, shape);
        backBuffer->Release();
        return drawn;
    }

    Reading reading{};
    const bool sampled = sample_frame(device, context, backBuffer, shape, reading);
    if (!g_reportedStart) {
        g_reportedStart = true;
        core::log::write(core::log::Channel::client,
                         core::log::Level::info,
                         "ev=splash_invert stage=start result=ok");
    }
    if (now - g_firstFrameTick <= kStartTraceMs && sampled) {
        trace("trace0", now - g_firstFrameTick, sampled, reading);
    }
    if (phase() == Phase::boot && sampled && reading.mean > kBlobFrameMean
        && reading.blobShare >= kBlobShareStart) {
        // The title showing through a bright splash: the dissolve has begun.
        begin_closing("dissolve", kRuleInFastMs);
    }
    const bool shaderReady = g_shader != nullptr && shape.SampleDesc.Count == kSingleSample
                             && ensure_frame_copy(device, shape);
    bool drawn = false;
    if (shaderReady) {
        Controls controls{};
        bool live = true;
        if (phase() == Phase::closing) {
            live = run_closing(now, sampled, reading, controls);
        } else {
            // Boot and menus phases: the wash only on a bright frame, so a fade or a gap stays dark.
            controls.washGain = !sampled || reading.mean > kWashFrameMean ? kWashBlend : 0.0F;
        }
        if (sampled) {
            // Only a bright frame (the loading screen) is inverted; the splash is dark by its textures.
            const float gate = std::clamp((reading.mean - kGateDark) / (kGateBright - kGateDark), 0.0F, 1.0F);
            controls.strength *= gate * gate * (3.0F - 2.0F * gate);
            // A crossfade between a bright screen and a dark one is a mid-grey frame that the gate would let
            // through half raw: the output is dimmed so that a uniform frame of this mean reads kTargetLuma at most.
            const float invertedLuma = (1.0F - reading.mean) * kBootGain * kTintLuma;
            const float predicted = reading.mean + (invertedLuma - reading.mean) * controls.strength;
            const float floor = std::clamp((reading.mean - kDimFloorLow) / (kDimFloorHigh - kDimFloorLow), 0.0F, 1.0F);
            const float wanted = (std::min)(1.0F, kTargetLuma / (std::max)(predicted, 0.001F));
            controls.dim = 1.0F + (wanted - 1.0F) * floor * floor * (3.0F - 2.0F * floor);
            if (phase() == Phase::menus) {
                // The loading emblem of the marble waiting screen: a dark frame with nothing saturated in it
                // (character select's cards and the title's icon are).
                const float off = std::clamp((reading.mean - kEmblemMeanOn) / (kEmblemMeanOff - kEmblemMeanOn), 0.0F, 1.0F);
                const float coloured = std::clamp((reading.saturatedShare - kEmblemSaturatedStart)
                                                      / (kEmblemSaturatedFull - kEmblemSaturatedStart),
                                                  0.0F, 1.0F);
                controls.emblem = (1.0F - off * off * (3.0F - 2.0F * off))
                                  * (1.0F - coloured * coloured * (3.0F - 2.0F * coloured));
            }
        }
        if (live && (controls.strength > 0.0F || controls.dim < 1.0F || controls.emblem > 0.0F)) {
            if (g_params != nullptr) {
                const EmblemParams params = emblem_params(shape, controls.emblem);
                context->UpdateSubresource(g_params, 0, nullptr, &params, 0, 0);
            }
            context->CopyResource(g_frameCopy, backBuffer);
            draw_shader_pass(*viewport, controls);
            drawn = true;
            g_covering = controls.strength >= kCoveringStrength;
            g_acting = controls.strength > 0.0F || controls.dim < 1.0F;
        }
    } else if (phase() == Phase::closing && sampled && reading.mean <= kBrightThreshold) {
        // Fallback without the shader: plain inversion until the first dark frame of the closing.
        enter_menus(now);
    } else if (!sampled || reading.mean > kBrightThreshold) {
        draw_inversion(*viewport);
        drawn = true;
    }
    backBuffer->Release();
    return drawn;
}

namespace {

/**
 * Draws one of character creation's passes inside the game's frame with the shader: a full-screen triangle, with its
 * own states, the last selection frame's parameters and the given mode. Saves and restores the state it changes.
 * @param ours The frame, depth, scene and stencil views the shader reads.
 * @param passTargets Render targets to draw into one at a time, or none for the bound ones (without their depth).
 */
[[nodiscard]] bool draw_pass(ID3D11DeviceContext* context, const std::array<ID3D11ShaderResourceView*, 4>& ours,
                             float mode, ID3D11BlendState* passBlend, ID3D11RenderTargetView* const* passTargets,
                             UINT passTargetCount, unsigned width, unsigned height) noexcept {
    if (context == nullptr || g_shader == nullptr || passBlend == nullptr) {
        return false;
    }
    AcquireSRWLockShared(&g_selectionLock);
    const bool haveSelection = g_haveSelection;
    EmblemParams params = g_selectionParams;
    ReleaseSRWLockShared(&g_selectionLock);
    params.sceneDepth = mode;
    ID3D11Device* device = nullptr;
    context->GetDevice(&device);
    const bool ready = haveSelection && device != nullptr && ensure_backdrop(device);
    release_com(device);
    if (!ready) {
        return false;
    }
    // The game's state, put back after the draw.
    ID3D11InputLayout* layout = nullptr;
    D3D11_PRIMITIVE_TOPOLOGY topology{};
    ID3D11VertexShader* vertex = nullptr;
    ID3D11GeometryShader* geometry = nullptr;
    ID3D11PixelShader* pixel = nullptr;
    std::array<ID3D11ShaderResourceView*, 4> views{};
    ID3D11Buffer* buffer = nullptr;
    ID3D11BlendState* blend = nullptr;
    std::array<float, 4> factor{};
    UINT mask = 0;
    ID3D11DepthStencilState* depthState = nullptr;
    UINT stencil = 0;
    ID3D11RasterizerState* raster = nullptr;
    std::array<D3D11_VIEWPORT, D3D11_VIEWPORT_AND_SCISSORRECT_OBJECT_COUNT_PER_PIPELINE> viewports{};
    UINT viewportCount = static_cast<UINT>(viewports.size());
    context->IAGetInputLayout(&layout);
    context->IAGetPrimitiveTopology(&topology);
    context->VSGetShader(&vertex, nullptr, nullptr);
    context->GSGetShader(&geometry, nullptr, nullptr);
    context->PSGetShader(&pixel, nullptr, nullptr);
    context->PSGetShaderResources(kFrameSlot, static_cast<UINT>(views.size()), views.data());
    context->PSGetConstantBuffers(kParamsSlot, 1, &buffer);
    context->OMGetBlendState(&blend, factor.data(), &mask);
    context->OMGetDepthStencilState(&depthState, &stencil);
    context->RSGetState(&raster);
    context->RSGetViewports(&viewportCount, viewports.data());
    // The depth buffer is read through our views: it must not stay bound for writing.
    std::array<ID3D11RenderTargetView*, D3D11_SIMULTANEOUS_RENDER_TARGET_COUNT> targets{};
    ID3D11DepthStencilView* depthTarget = nullptr;
    context->OMGetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), &depthTarget);
    if (depthTarget != nullptr && passTargetCount == 0) {
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), nullptr);
    }

    context->UpdateSubresource(g_backdropParams, 0, nullptr, &params, 0, 0);
    context->IASetInputLayout(nullptr);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->VSSetShader(g_backdropVertex, nullptr, 0);
    context->GSSetShader(nullptr, nullptr, 0);
    context->PSSetShader(g_shader, nullptr, 0);
    context->PSSetShaderResources(kFrameSlot, static_cast<UINT>(ours.size()), ours.data());
    context->PSSetConstantBuffers(kParamsSlot, 1, &g_backdropParams);
    context->OMSetBlendState(passBlend, nullptr, kAllSamples);
    context->OMSetDepthStencilState(g_backdropDepth, 0);
    context->RSSetState(g_backdropRaster);
    const D3D11_VIEWPORT viewport{0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height), 0.0F, 1.0F};
    context->RSSetViewports(1, &viewport);
    if (passTargetCount == 0) {
        context->Draw(3, 0);
    }
    for (UINT index = 0; index < passTargetCount; ++index) {
        ID3D11RenderTargetView* target = passTargets[index];
        context->OMSetRenderTargets(1, &target, nullptr);
        context->Draw(3, 0);
    }

    context->IASetInputLayout(layout);
    context->IASetPrimitiveTopology(topology);
    context->VSSetShader(vertex, nullptr, 0);
    context->GSSetShader(geometry, nullptr, 0);
    context->PSSetShader(pixel, nullptr, 0);
    context->PSSetShaderResources(kFrameSlot, static_cast<UINT>(views.size()), views.data());
    context->PSSetConstantBuffers(kParamsSlot, 1, &buffer);
    context->OMSetBlendState(blend, factor.data(), mask);
    context->OMSetDepthStencilState(depthState, stencil);
    context->RSSetState(raster);
    context->RSSetViewports(viewportCount, viewports.data());
    if (depthTarget != nullptr || passTargetCount != 0) {
        context->OMSetRenderTargets(static_cast<UINT>(targets.size()), targets.data(), depthTarget);
    }
    for (auto*& target : targets) {
        release_com(target);
    }
    release_com(depthTarget);
    release_com(layout);
    release_com(vertex);
    release_com(geometry);
    release_com(pixel);
    for (auto*& view : views) {
        release_com(view);
    }
    release_com(buffer);
    release_com(blend);
    release_com(depthState);
    release_com(raster);
    return true;
}

} // namespace

bool draw_backdrop(ID3D11DeviceContext* context, ID3D11ShaderResourceView* scene, ID3D11ShaderResourceView* depth,
                   ID3D11ShaderResourceView* stencilView, unsigned width, unsigned height, bool wallDark) noexcept {
    if (scene == nullptr || depth == nullptr || stencilView == nullptr) {
        return false;
    }
    // The scene is both the frame (mode 3 reads no interface) and the scene the backdrop is made from.
    const std::array<ID3D11ShaderResourceView*, 4> ours{scene, depth, scene, stencilView};
    return draw_pass(context, ours, wallDark ? 3.25F : 3.0F, g_opaqueBlend, nullptr, 0, width, height);
}

bool draw_ambient(ID3D11DeviceContext* context, ID3D11RenderTargetView* const* targets, unsigned targetCount,
                  ID3D11ShaderResourceView* depth, ID3D11ShaderResourceView* stencilView, unsigned width,
                  unsigned height) noexcept {
    if (targets == nullptr || targetCount == 0 || depth == nullptr || stencilView == nullptr) {
        return false;
    }
    // Only the depth and the stencil are read; the depth also stands in for the frame's size. The first target
    // holds the diffuse light and the second its reflections (specular).
    const std::array<ID3D11ShaderResourceView*, 4> ours{depth, depth, depth, stencilView};
    bool drawn = draw_pass(context, ours, 5.0F, g_ambientBlend, targets, 1, width, height);
    if (drawn && targetCount > 1) {
        drawn = draw_pass(context, ours, 6.0F, g_ambientBlend, targets + 1, 1, width, height);
    }
    return drawn;
}

/** Frees the layer's device objects. The phase survives, so a device change mid-boot carries on. */
void release() noexcept {
    release_com(g_backdropVertex);
    release_com(g_backdropParams);
    release_com(g_backdropRaster);
    release_com(g_backdropDepth);
    release_com(g_ambientBlend);
    g_backdropTried = false;
    release_com(g_frameView);
    release_com(g_frameCopy);
    g_frameCopyDesc = {};
    release_com(g_shader);
    g_shaderTried = false;
    release_com(g_params);
    release_com(g_staging);
    g_stagingFormat = DXGI_FORMAT_UNKNOWN;
    release_com(g_opaqueBlend);
    release_com(g_invertBlend);
}

/** Records that the client entered the title-screen state, which starts the closing sequence. */
void note_title_screen() noexcept {
    begin_closing("state", kRuleInMs);
}

void note_state(std::string_view name) noexcept {
    if (name == "bootflow:start") {
        note_title_screen();
    } else if (!name.starts_with("bootflow:") && !name.starts_with("character:")
               && phase() == Phase::menus) {
        // The world is loading: whatever is bright from now on is the game's own.
        finish("state");
    }
}

bool released() noexcept {
    return phase() == Phase::menus || phase() == Phase::done;
}

bool covering() noexcept {
    return g_covering;
}

bool acting() noexcept {
    return g_acting;
}

bool sample_mean(ID3D11Device* device,
                 ID3D11DeviceContext* context,
                 ID3D11Texture2D* backBuffer,
                 const D3D11_TEXTURE2D_DESC& shape,
                 float& mean) noexcept {
    Reading reading{};
    if (!sample_frame(device, context, backBuffer, shape, reading)) {
        return false;
    }
    mean = reading.mean;
    return true;
}

} // namespace sunrise::client::hooks::graphics::renderer::splash_invert
