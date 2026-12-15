#include "graphics_select_light.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>

#include <imgui.h>

namespace sunrise::client::hooks::graphics::renderer::select_light {
namespace {

/*
 * Character select of this client is drawn for a white theme (the splash marble behind it), which the bootflow
 * override dims to the stock dark theme. The shaft of light from the top left in the dark theme is not in any of
 * the screen's textures, so this layer draws it: a soft warm band from the top-left corner down towards the
 * character, brightest at the top and fading along its length and to both edges. It goes in the background draw
 * list, over the game's frame and under the overlay's own windows, with plain alpha blending, so it brightens what
 * is under it.
 */

/** The state of character select. */
constexpr std::string_view kSelectState = "character:signin";
/** The band's colour (8-bit): a warm white, like the reference light (45, 42, 37 over a neutral 8). */
constexpr int kRed = 255;
constexpr int kGreen = 236;
constexpr int kBlue = 205;
/** Opacity at the top of the band: the reference reads 45..57 there over a dark ground. */
constexpr float kPeakAlpha = 0.30F;
/** How the opacity falls along the band: (1 - t)^kFalloff. */
constexpr float kFalloff = 0.75F;
/** The band's axis, as fractions of the viewport (x of width, y of height), from above the top edge... */
constexpr float kTopX = 0.11F;
constexpr float kTopY = -0.05F;
/** ...to where it has faded out, past the character's shoulders. */
constexpr float kBottomX = 0.24F;
constexpr float kBottomY = 0.75F;
/** Its width, as a fraction of the viewport width, at the top and at the bottom. */
constexpr float kTopWidth = 0.22F;
constexpr float kBottomWidth = 0.16F;
/** The faint lift of the floor under the character (the reference reads 15..19 at the bottom middle): an ellipse
 * centred below the bottom edge, fading to its rim. Centre and radii as fractions of the viewport. */
constexpr float kFloorX = 0.42F;
constexpr float kFloorY = 1.02F;
constexpr float kFloorRadiusX = 0.34F;
constexpr float kFloorRadiusY = 0.40F;
constexpr float kFloorAlpha = 0.06F;
constexpr int kFloorSegments = 48;
/** Segments along the band (the fade is drawn per segment). */
constexpr int kSegments = 24;
/** Fade in after character select appears, and out when it ends. */
constexpr float kFadeSeconds = 0.8F;

using Clock = std::chrono::steady_clock;

std::atomic<bool> g_selecting{false};
/** When the last change of g_selecting was seen by draw (presentation thread only). */
bool g_shownSelecting{false};
Clock::time_point g_changed{};
float g_level{};

/** @return The colour at this opacity. */
[[nodiscard]] ImU32 colour(float alpha) noexcept {
    const int a = std::clamp(static_cast<int>(alpha * 255.0F + 0.5F), 0, 255);
    return IM_COL32(kRed, kGreen, kBlue, a);
}

/** Advances the fade; @return the layer's level, 0..1. */
[[nodiscard]] float advance() noexcept {
    const bool selecting = g_selecting.load(std::memory_order_acquire);
    const Clock::time_point now = Clock::now();
    if (selecting != g_shownSelecting) {
        g_shownSelecting = selecting;
        g_changed = now;
    }
    const float elapsed = std::chrono::duration<float>(now - g_changed).count();
    const float step = std::clamp(elapsed / kFadeSeconds, 0.0F, 1.0F);
    const float target = selecting ? 1.0F : 0.0F;
    g_level = g_level + (target - g_level) * step;
    if (std::abs(g_level - target) < 0.002F) {
        g_level = target;
    }
    return g_level;
}

} // namespace

bool selecting() noexcept {
    return g_selecting.load(std::memory_order_acquire);
}

float level() noexcept {
    return advance();
}

bool draw() noexcept {
    const float level = advance();
    if (level <= 0.0F) {
        return false;
    }
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (viewport == nullptr || viewport->Size.x <= 0.0F || viewport->Size.y <= 0.0F) {
        return false;
    }
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    const ImVec2 origin = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const ImVec2 top{origin.x + kTopX * size.x, origin.y + kTopY * size.y};
    const ImVec2 bottom{origin.x + kBottomX * size.x, origin.y + kBottomY * size.y};
    const float axisX = bottom.x - top.x;
    const float axisY = bottom.y - top.y;
    const float length = std::sqrt(axisX * axisX + axisY * axisY);
    if (length <= 0.0F) {
        return false;
    }
    // The unit normal to the axis: the band's width is laid out along it.
    const float normalX = -axisY / length;
    const float normalY = axisX / length;

    // Three lanes across the band (left edge, middle, right edge): the edges clear, the middle lit.
    constexpr int kLanes = 3;
    constexpr int kVertices = (kSegments + 1) * kLanes;
    constexpr int kIndices = kSegments * (kLanes - 1) * 6;
    list->PrimReserve(kIndices, kVertices);
    const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    const auto first = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
    for (int segment = 0; segment <= kSegments; ++segment) {
        const float t = static_cast<float>(segment) / static_cast<float>(kSegments);
        const float x = top.x + axisX * t;
        const float y = top.y + axisY * t;
        const float half = 0.5F * size.x * (kTopWidth + (kBottomWidth - kTopWidth) * t);
        const float alpha = level * kPeakAlpha * std::pow(1.0F - t, kFalloff);
        list->PrimWriteVtx(ImVec2{x - normalX * half, y - normalY * half}, uv, colour(0.0F));
        list->PrimWriteVtx(ImVec2{x, y}, uv, colour(alpha));
        list->PrimWriteVtx(ImVec2{x + normalX * half, y + normalY * half}, uv, colour(0.0F));
    }
    for (int segment = 0; segment < kSegments; ++segment) {
        for (int lane = 0; lane < kLanes - 1; ++lane) {
            const auto a = static_cast<ImDrawIdx>(first + segment * kLanes + lane);
            const auto b = static_cast<ImDrawIdx>(a + 1);
            const auto c = static_cast<ImDrawIdx>(a + kLanes);
            const auto d = static_cast<ImDrawIdx>(c + 1);
            list->PrimWriteIdx(a);
            list->PrimWriteIdx(b);
            list->PrimWriteIdx(d);
            list->PrimWriteIdx(a);
            list->PrimWriteIdx(d);
            list->PrimWriteIdx(c);
        }
    }

    // The floor's lift: a fan from the centre (lit) to the rim (clear).
    const ImVec2 centre{origin.x + kFloorX * size.x, origin.y + kFloorY * size.y};
    list->PrimReserve(kFloorSegments * 3, kFloorSegments + 2);
    const auto hub = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
    list->PrimWriteVtx(centre, uv, colour(level * kFloorAlpha));
    constexpr float kTurn = 6.28318530718F;
    for (int segment = 0; segment <= kFloorSegments; ++segment) {
        const float angle = kTurn * static_cast<float>(segment) / static_cast<float>(kFloorSegments);
        list->PrimWriteVtx(ImVec2{centre.x + std::cos(angle) * kFloorRadiusX * size.x,
                                  centre.y + std::sin(angle) * kFloorRadiusY * size.y},
                           uv,
                           colour(0.0F));
    }
    for (int segment = 0; segment < kFloorSegments; ++segment) {
        list->PrimWriteIdx(hub);
        list->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 1 + segment));
        list->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 2 + segment));
    }
    return true;
}

void note_state(std::string_view name) noexcept {
    g_selecting.store(name == kSelectState, std::memory_order_release);
}

} // namespace sunrise::client::hooks::graphics::renderer::select_light
