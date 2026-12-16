#include "interface_language.h"
#include "launcher_ui.h"
#include "launcher_version.h"

#include "game_language.h"
#include "mod_manager.h"
#include "player_name.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <string_view>
#include <initializer_list>

namespace solstice::launcher::ui {
namespace {

// Sunrise's theme (Sunrise/src/core/ui/theme/sunrise_ui_theme.cpp), so the launcher matches the in-game overlay.
constexpr ImVec4 kText{0.96F, 0.94F, 0.89F, 1.0F};
constexpr ImVec4 kMutedText{0.68F, 0.72F, 0.79F, 1.0F};
constexpr ImVec4 kWindow{0.035F, 0.040F, 0.075F, 1.0F};
constexpr ImVec4 kPanel{0.052F, 0.058F, 0.100F, 1.0F};
constexpr ImVec4 kControl{0.090F, 0.098F, 0.160F, 1.0F};
constexpr ImVec4 kControlHovered{0.135F, 0.145F, 0.225F, 1.0F};
constexpr ImVec4 kAccent{0.89F, 0.72F, 0.39F, 1.0F};
constexpr ImVec4 kAccentHovered{0.96F, 0.82F, 0.52F, 1.0F};
constexpr ImVec4 kAccentActive{0.60F, 0.42F, 0.15F, 1.0F};
constexpr ImVec4 kBorder{0.115F, 0.133F, 0.19F, 1.0F};
constexpr ImVec4 kGood{0.45F, 0.80F, 0.52F, 1.0F};
constexpr ImVec4 kBad{0.92F, 0.42F, 0.38F, 1.0F};
constexpr ImVec4 kInkOnGold{0.08F, 0.06F, 0.03F, 1.0F};

constexpr float kLeftColumn = 300.0F;
constexpr float kCardGap = 14.0F;

[[nodiscard]] ImU32 colour(const ImVec4& value) { return ImGui::ColorConvertFloat4ToU32(value); }

} // namespace

/** A round mark: a gold-green disc with a tick when met, a red ring with a cross when not. */
void status_mark(bool ok, float scale) {
    const float size = ImGui::GetTextLineHeight();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const ImVec2 centre{at.x + size * 0.5F, at.y + size * 0.5F};
    const float radius = size * 0.42F;
    ImDrawList* list = ImGui::GetWindowDrawList();
    if (ok) {
        list->AddCircleFilled(centre, radius, colour(kGood));
        const ImVec2 tick[] = {{centre.x - radius * 0.45F, centre.y + radius * 0.02F},
                               {centre.x - radius * 0.10F, centre.y + radius * 0.38F},
                               {centre.x + radius * 0.50F, centre.y - radius * 0.35F}};
        list->AddPolyline(tick, 3, colour(kWindow), ImDrawFlags_None, 2.0F * scale);
    } else {
        list->AddCircle(centre, radius, colour(kBad), 0, 1.5F * scale);
        const float arm = radius * 0.40F;
        list->AddLine({centre.x - arm, centre.y - arm}, {centre.x + arm, centre.y + arm}, colour(kBad), 1.5F * scale);
        list->AddLine({centre.x - arm, centre.y + arm}, {centre.x + arm, centre.y - arm}, colour(kBad), 1.5F * scale);
    }
    ImGui::Dummy({size, size});
    ImGui::SameLine(0.0F, 8.0F * scale);
}

void card_title(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kAccent);
    ImGui::TextUnformatted(text);
    ImGui::PopStyleColor();
    ImGui::Spacing();
}

[[nodiscard]] bool begin_card(const char* id, float height, float scale) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {16.0F * scale, 14.0F * scale});
    const bool open = ImGui::BeginChild(id, {0.0F, height}, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    return open;
}

void card_gap(float scale) { ImGui::Dummy({0.0F, kCardGap * scale - ImGui::GetStyle().ItemSpacing.y}); }

bool gold_button(const char* label, const Assets& assets, ImVec2 size) {
    ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHovered);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, kAccentActive);
    ImGui::PushStyleColor(ImGuiCol_Text, kInkOnGold);
    ImGui::PushFont(assets.button, 0.0F);
    const bool pressed = ImGui::Button(label, size);
    ImGui::PopFont();
    ImGui::PopStyleColor(4);
    return pressed;
}

void error_text(const char* text) {
    ImGui::PushStyleColor(ImGuiCol_Text, kBad);
    ImGui::TextWrapped("%s", text);
    ImGui::PopStyleColor();
}

namespace {

/** Why Play is disabled, in one line; empty when it is enabled. */
[[nodiscard]] std::string blocked_reason(const Snapshot& state) {
    if (!state.gameFound) {
        return tr("Selecciona la carpeta que contiene destiny2.exe.", "Select the folder containing destiny2.exe.");
    }
    if (state.gameRunning) {
        return tr("Destiny 2 ya está abierto.", "Destiny 2 is already running.");
    }
    if (state.phase == CheckPhase::running || state.phase == CheckPhase::idle) {
        return tr("Comprobando tu cuenta con Steam…", "Checking your Steam account…");
    }
    if (state.phase == CheckPhase::awaitingSteam) {
        return tr("Cuando hayas iniciado sesión en Steam, pulsa Verificar.", "After signing in to Steam, select Verify.");
    }
    if (state.phase == CheckPhase::failed) {
        return tr("No se pudo comprobar tu cuenta: abre Steam y pulsa Reintentar.", "Could not verify your account. Open Steam and select Retry.");
    }
    if (!state.report.meets_requirements()) {
        return tr("Revisa las expansiones necesarias para jugar.", "Check the required expansions before playing.");
    }
    if (state.installedRelease.empty()) {
        return tr("Project Solstice no está instalado en esta carpeta.", "Project Solstice is not installed in this folder.");
    }
    if (state.simulation != Simulation::none) {
        return tr("Simulación de prueba: Jugar está desactivado.", "Test mode. Play is disabled.");
    }
    return {};
}

void draw_brand(const char* subtitle, const Assets& assets, float scale) {
    const float logo = 168.0F * scale;
    const float column = kLeftColumn * scale;
    ImGui::SetCursorPosX((column - logo) * 0.5F);
    ImGui::SetCursorPosY(56.0F * scale);
    if (assets.logo != ImTextureID{}) {
        ImGui::Image(ImTextureRef(assets.logo), {logo, logo});
    } else {
        ImGui::Dummy({logo, logo});
    }
    ImGui::Spacing();
    ImGui::PushFont(assets.title, 0.0F);
    const char* name = "PROJECT SOLSTICE";
    ImGui::SetCursorPosX((column - ImGui::CalcTextSize(name).x) * 0.5F);
    ImGui::TextUnformatted(name);
    ImGui::PopFont();
    const char* build = "Destiny 2  ·  build 86657";
    ImGui::SetCursorPosX((column - ImGui::CalcTextSize(build).x) * 0.5F);
    ImGui::TextDisabled("%s", build);
    ImGui::Spacing();
    ImGui::SetCursorPosX((column - ImGui::CalcTextSize(subtitle).x) * 0.5F);
    ImGui::TextDisabled("%s", subtitle);
}

} // namespace

void apply_theme(float scale) {
    ImGuiStyle style{};
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = {28.0F, 24.0F};
    style.FramePadding = {14.0F, 9.0F};
    style.ItemSpacing = {10.0F, 8.0F};
    style.WindowRounding = 0.0F;
    style.ChildRounding = 8.0F;
    style.FrameRounding = 6.0F;
    style.WindowBorderSize = 0.0F;
    style.ChildBorderSize = 1.0F;
    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = kText;
    colors[ImGuiCol_TextDisabled] = kMutedText;
    colors[ImGuiCol_WindowBg] = kWindow;
    colors[ImGuiCol_ChildBg] = kPanel;
    colors[ImGuiCol_PopupBg] = kPanel;
    colors[ImGuiCol_Border] = kBorder;
    colors[ImGuiCol_Button] = kControl;
    colors[ImGuiCol_ButtonHovered] = kControlHovered;
    colors[ImGuiCol_ButtonActive] = kAccentActive;
    colors[ImGuiCol_Separator] = kBorder;
    colors[ImGuiCol_NavCursor] = kAccent;
    colors[ImGuiCol_FrameBg] = kControl;
    colors[ImGuiCol_FrameBgHovered] = kControlHovered;
    colors[ImGuiCol_FrameBgActive] = kControlHovered;
    colors[ImGuiCol_Header] = kControlHovered;
    colors[ImGuiCol_HeaderHovered] = kControlHovered;
    colors[ImGuiCol_HeaderActive] = kAccentActive;
    colors[ImGuiCol_CheckMark] = kAccent;
    style.ScaleAllSizes(scale);
    ImGui::GetStyle() = style;
}

void begin_page(const char* subtitle, const Assets& assets, float scale) {
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::Begin("Project Solstice",
                 nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoBringToFrontOnFocus);
    ImGui::PushFont(assets.body, 0.0F);

    // A warm glow behind the logo: the sun of the brand, drawn rather than painted into the image.
    ImDrawList* background = ImGui::GetWindowDrawList();
    const ImVec2 glow{viewport->WorkPos.x + kLeftColumn * scale * 0.5F, viewport->WorkPos.y + 140.0F * scale};
    constexpr int kGlowSegments = 72;
    const float glowRadius = 300.0F * scale;
    const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
    background->PrimReserve(kGlowSegments * 3, kGlowSegments + 2);
    const auto hub = static_cast<ImDrawIdx>(background->_VtxCurrentIdx);
    background->PrimWriteVtx(glow, white, colour({0.89F, 0.72F, 0.39F, 0.13F}));
    for (int segment = 0; segment <= kGlowSegments; ++segment) {
        const float angle = 6.28318530718F * static_cast<float>(segment) / static_cast<float>(kGlowSegments);
        background->PrimWriteVtx({glow.x + std::cos(angle) * glowRadius, glow.y + std::sin(angle) * glowRadius},
                                 white,
                                 colour({0.89F, 0.72F, 0.39F, 0.0F}));
    }
    for (int segment = 0; segment < kGlowSegments; ++segment) {
        background->PrimWriteIdx(hub);
        background->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 1 + segment));
        background->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 2 + segment));
    }

    ImGui::BeginGroup();
    draw_brand(subtitle, assets, scale);
    ImGui::EndGroup();

    ImGui::SetCursorPos({kLeftColumn * scale, 28.0F * scale});
    ImGui::BeginGroup();
    const float width = viewport->WorkSize.x - kLeftColumn * scale - 28.0F * scale;
    ImGui::PushItemWidth(width);
    ImGui::BeginChild("cards", {width, 0.0F}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
}

void end_page() {
    ImGui::EndChild();
    ImGui::PopItemWidth();
    ImGui::EndGroup();
    ImGui::PopFont();
    ImGui::End();
}

float foot_y(float buttonHeight, float scale) { return ImGui::GetWindowHeight() - buttonHeight - 64.0F * scale; }

namespace {

// Launcher navigation and project status.
enum class Tab { play, expansions, install, mods, settings, news, campaigns };
ImGuiTextFilter g_search;
int g_modFilter = 0; // 0 all, 1 weapons, 2 maps, 3 other
std::string g_confirmRemove;
Tab g_tab = Tab::play;
double g_closeTime = -1;


constexpr float kTitleBar = 44.0F;


[[nodiscard]] ImVec4 with_alpha(ImVec4 value, float alpha) {
    value.w = alpha;
    return value;
}

/** Text with extra space between letters, which ImGui does not do by itself. */
void tracked_text(ImDrawList* list, ImFont* font, float size, ImVec2 at, ImU32 tint, const char* text, float tracking) {
    for (const char* cursor = text; *cursor != '\0';) {
        const char* next = cursor + 1;
        while ((*next & 0xC0) == 0x80) {
            ++next;
        }
        list->AddText(font, size, at, tint, cursor, next);
        at.x += font->CalcTextSizeA(size, FLT_MAX, 0.0F, cursor, next).x + tracking;
        cursor = next;
    }
}

[[nodiscard]] float tracked_width(ImFont* font, float size, const char* text, float tracking) {
    float width = 0.0F;
    for (const char* cursor = text; *cursor != '\0';) {
        const char* next = cursor + 1;
        while ((*next & 0xC0) == 0x80) {
            ++next;
        }
        width += font->CalcTextSizeA(size, FLT_MAX, 0.0F, cursor, next).x + tracking;
        cursor = next;
    }
    return width - tracking;
}

// Offsets belong to the background grid. The pointer only touches grains along its path.
struct SandField {
    std::vector<ImVec2> offsets;
    int columns{};
    ImVec2 previous{};
    struct Pulse {
        ImVec2 centre{};
        float progress{1};
    };
    Pulse pulses[4];
    int nextPulse{};
    bool tracking{};
};

void draw_backdrop(ImVec2 origin, ImVec2 end, float scale) {
    auto* list = ImGui::GetBackgroundDrawList();
    list->AddRectFilled(origin, end, IM_COL32(5, 8, 16, 255));
    const float t = static_cast<float>(ImGui::GetTime()) * 0.42F;
    const float width = (end.x - origin.x) / scale;
    const float height = (end.y - origin.y) / scale;
    const auto& io = ImGui::GetIO();
    const bool inside = io.MousePos.x >= origin.x && io.MousePos.x < end.x
                     && io.MousePos.y >= origin.y && io.MousePos.y < end.y;
    const ImVec2 mouse = inside ? ImVec2{(io.MousePos.x - origin.x) / scale, (io.MousePos.y - origin.y) / scale}
                                : ImVec2{};
    constexpr float pitch = 5;
    const int columns = static_cast<int>(std::ceil(width / pitch));
    const int rows = static_cast<int>(std::ceil(height / pitch));
    static SandField sand;
    const auto count = static_cast<std::size_t>(columns) * rows;
    if (sand.columns != columns || sand.offsets.size() != count) {
        sand.offsets.assign(count, ImVec2{});
        sand.columns = columns;
        sand.tracking = false;
    }

    // Sweep the entire segment between frames so fast strokes never leave a dotted path.
    const bool continuous = inside && sand.tracking && io.DeltaTime < 0.15F;
    const ImVec2 start = continuous ? sand.previous : mouse;
    const float dx = mouse.x - start.x;
    const float dy = mouse.y - start.y;
    const float length = std::hypot(dx, dy);
    sand.previous = mouse;
    sand.tracking = inside;
    const float settle = std::exp(-6 * io.DeltaTime);
    const float response = 1 - std::exp(-length / 18);
    const float strength = io.MouseDown[0] ? 5.0F : 3.5F;
    constexpr float pulseRadius = 255.0F;
    constexpr float pulseHalfWidth = 43.0F;
    constexpr float pulseReach = pulseRadius + pulseHalfWidth;
    for (auto& pulse : sand.pulses) {
        pulse.progress = std::min(1.0F, pulse.progress + io.DeltaTime / 0.80F);
    }
    if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        sand.pulses[sand.nextPulse] = {mouse, 0};
        sand.nextPulse = (sand.nextPulse + 1) % IM_ARRAYSIZE(sand.pulses);
    }

    const float drift = 65 * std::sin(t);
    for (int row = 0; row < rows; ++row) {
        const float y = row * pitch;
        const float shift = 78 * std::sin(y * 0.012F + t);
        for (int col = 0; col < columns; ++col) {
            const float x = col * pitch;
            const float u = x + shift;
            const float v = y + 50 * std::sin(x * 0.011F - t);
            const auto glow = [u, v](float cx, float cy, float rx, float ry) {
                const float dx = (u - cx) / rx;
                const float dy = (v - cy) / ry;
                const float amount = std::max(0.0F, 1 - dx * dx - dy * dy);
                return amount * amount;
            };
            const float gold = glow(95 + drift, -20, 590, 320) + glow(width - 40, 455 + drift, 510, 380);
            const float blue = glow(width - 205, 75 + drift, 615, 450) + glow(150, height - 110, 550, 310);
            // Only the background determines which dots exist and how they look.
            const float power = std::min(1.0F, gold + blue);
            constexpr int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
            const float density = power - bayer[row % 4][col % 4] * 0.031F;
            auto& offset = sand.offsets[static_cast<std::size_t>(row) * columns + col];
            if (density <= 0.025F) {
                offset = {};
                continue;
            }
            // Brush the grains in the direction of travel, without clearing a channel.
            offset.x *= settle;
            offset.y *= settle;
            if (length > 0) {
                const float projection = ((x - start.x) * dx + (y - start.y) * dy) / (length * length);
                const float fraction = std::clamp(projection, 0.0F, 1.0F);
                const float uDist = x - start.x - fraction * dx;
                const float vDist = y - start.y - fraction * dy;
                constexpr float reach = 42;
                const float falloff = 1 - (uDist * uDist + vDist * vDist) / (reach * reach);
                if (falloff > 0) {
                    const unsigned seed = (row * 137U + col * 317U) * 2654435761U;
                    const float grain = 0.65F + static_cast<float>(seed >> 24) / 600;
                    const float weight = response * falloff * falloff;
                    offset.x += (strength * grain * dx / length - offset.x) * weight;
                    offset.y += (strength * grain * dy / length - offset.y) * weight;
                }
            }

            // Each click stays at its original position. Only already visible dots respond.
            ImVec2 p{x + offset.x, y + offset.y};
            float flash = 0;
            for (const auto& pulse : sand.pulses) {
                if (pulse.progress >= 1) {
                    continue;
                }
                const float rx = x - pulse.centre.x;
                const float ry = y - pulse.centre.y;
                const float r2 = rx * rx + ry * ry;
                if (r2 > pulseReach * pulseReach) {
                    continue;
                }
                const float r = std::sqrt(r2);
                const float phase = (r - pulseRadius * pulse.progress) / pulseHalfWidth;
                if (std::abs(phase) < 1) {
                    const float envelope = 1 - phase * phase;
                    const float wave = envelope * envelope * (1 - pulse.progress);
                    const float nudge = 5 * wave / std::max(5.0F, r);
                    p.x += rx * nudge;
                    p.y += ry * nudge;
                    flash = std::max(flash, wave);
                }
            }
            const auto ink = IM_COL32(20 + 164 * gold + 15 * blue, 28 + 110 * gold + 40 * blue,
                                      48 + 20 * gold + 79 * blue, 48 + 145 * power + 60 * flash);
            const float half = (0.65F + 1.55F * density + 0.7F * flash) * scale;
            const ImVec2 centre{origin.x + p.x * scale, origin.y + p.y * scale};
            list->AddRectFilled({centre.x - half, centre.y - half}, {centre.x + half, centre.y + half}, ink);
        }
    }
    // Preserve contrast behind the title bar and the account name as waves pass underneath.
    const auto shade = IM_COL32(5, 8, 16, 195);
    list->AddRectFilledMultiColor(origin, {end.x, origin.y + 125 * scale}, shade, shade, 0, 0);
    const auto dim = IM_COL32(5, 8, 16, 178);
    const ImVec2 left{end.x - 380 * scale, origin.y + 98 * scale};
    list->AddRectFilledMultiColor(left, {end.x, origin.y + 168 * scale}, 0, dim, dim, 0);
    list->AddRectFilledMultiColor({left.x, origin.y + 168 * scale}, {end.x, origin.y + 280 * scale}, 0, dim, 0, 0);
}

// A circular wipe on startup and on the title-bar close command.
bool transition(const Assets& assets, ImVec2 origin, ImVec2 size, Actions& actions) {
    if (assets.capture) {
        actions.close = g_closeTime >= 0;
        return false;
    }
    const double now = ImGui::GetTime();
    const bool exit = g_closeTime >= 0;
    const float age = static_cast<float>(exit ? now - g_closeTime : now);
    if (age >= (exit ? 0.55F : 1.95F)) {
        actions.close = exit;
        return false;
    }
    actions = {};
    const float phase = exit ? age / 0.38F : (1.95F - age) / 0.5F;
    const float p = std::clamp(phase, 0.0F, 1.0F);
    const ImVec2 centre{origin.x + size.x / 2, origin.y + size.y / 2};
    const float radius = std::hypot(size.x, size.y) * 0.51F * p * p * (3 - 2 * p);
    auto* list = ImGui::GetForegroundDrawList();
    list->AddCircleFilled(centre, radius, colour(kAccent), 128);
    const float pitch = size.x / 250;
    for (float y = pitch; y < size.y; y += pitch) {
        const float dy = y - size.y / 2;
        const float dx = std::sqrt(std::max(0.0F, radius * radius - dy * dy));
        for (float x = 0; x < dx; x += pitch) {
            const float side = pitch * 0.45F;
            for (int sign : {-1, 1}) {
                const ImVec2 point{centre.x + sign * x, origin.y + y};
                list->AddRectFilled(point, {point.x + side, point.y + side}, IM_COL32(35, 23, 7, 88));
            }
        }
    }
    const float half = std::min(radius * 0.46F, size.y * 0.168F * std::min(1.0F, age * (exit ? 3.5F : 1.2F)));
    if (assets.logo && half > 0) {
        list->AddImage(ImTextureRef(assets.logo), {centre.x - half, centre.y - half},
                       {centre.x + half, centre.y + half}, {0, 0}, {1, 1}, IM_COL32(5, 8, 19, 255));
    }
    return true;
}

/** A small icon drawn from lines, so no icon font is needed. */
enum class Icon { play, list, box, folder, user, minimize, close, chevron, refresh, grid, settings };

void draw_icon(ImDrawList* list, Icon icon, ImVec2 centre, float size, ImU32 tint, float scale) {
    const float h = size * 0.5F;
    const float line = 1.5F * scale;
    switch (icon) {
    case Icon::play:
        list->AddTriangleFilled({centre.x - h * 0.6F, centre.y - h * 0.75F}, {centre.x - h * 0.6F, centre.y + h * 0.75F},
                                {centre.x + h * 0.8F, centre.y}, tint);
        break;
    case Icon::list:
        for (int row = -1; row <= 1; ++row) {
            const float y = centre.y + static_cast<float>(row) * h * 0.6F;
            list->AddLine({centre.x - h * 0.8F, y}, {centre.x + h * 0.8F, y}, tint, line);
        }
        break;
    case Icon::box:
        list->AddRect({centre.x - h * 0.75F, centre.y - h * 0.75F}, {centre.x + h * 0.75F, centre.y + h * 0.75F}, tint,
                      2.0F * scale, 0, line);
        list->AddLine({centre.x - h * 0.75F, centre.y - h * 0.2F}, {centre.x + h * 0.75F, centre.y - h * 0.2F}, tint, line);
        break;
    case Icon::folder:
        list->AddRect({centre.x - h * 0.85F, centre.y - h * 0.5F}, {centre.x + h * 0.85F, centre.y + h * 0.7F}, tint,
                      2.0F * scale, 0, line);
        list->AddLine({centre.x - h * 0.85F, centre.y - h * 0.5F}, {centre.x - h * 0.3F, centre.y - h * 0.8F}, tint, line);
        list->AddLine({centre.x - h * 0.3F, centre.y - h * 0.8F}, {centre.x, centre.y - h * 0.5F}, tint, line);
        break;
    case Icon::user:
        list->AddCircle({centre.x, centre.y - h * 0.35F}, h * 0.38F, tint, 0, line);
        list->PathArcTo({centre.x, centre.y + h * 0.9F}, h * 0.75F, 3.14159F * 1.15F, 3.14159F * 1.85F);
        list->PathStroke(tint, ImDrawFlags_None, line);
        break;
    case Icon::minimize:
        list->AddLine({centre.x - h * 0.6F, centre.y}, {centre.x + h * 0.6F, centre.y}, tint, line * 0.8F);
        break;
    case Icon::close:
        list->AddLine({centre.x - h * 0.55F, centre.y - h * 0.55F}, {centre.x + h * 0.55F, centre.y + h * 0.55F}, tint, line * 0.8F);
        list->AddLine({centre.x - h * 0.55F, centre.y + h * 0.55F}, {centre.x + h * 0.55F, centre.y - h * 0.55F}, tint, line * 0.8F);
        break;
    case Icon::chevron:
        list->AddLine({centre.x - h * 0.45F, centre.y - h * 0.2F}, {centre.x, centre.y + h * 0.25F}, tint, line);
        list->AddLine({centre.x, centre.y + h * 0.25F}, {centre.x + h * 0.45F, centre.y - h * 0.2F}, tint, line);
        break;
    case Icon::settings:
        for (int i = -1; i <= 1; ++i) {
            const float y = centre.y + i * h * 0.65F;
            const float x = centre.x + (i == 0 ? 0.32F : -0.32F) * h;
            list->AddLine({centre.x - h, y}, {centre.x + h, y}, tint, line);
            list->AddCircleFilled({x, y}, 2 * scale, tint);
        }
        break;
    case Icon::grid:
        for (int row = 0; row < 2; ++row) {
            for (int column = 0; column < 2; ++column) {
                const float x = centre.x - h * 0.75F + static_cast<float>(column) * h * 0.85F;
                const float y = centre.y - h * 0.75F + static_cast<float>(row) * h * 0.85F;
                list->AddRect({x, y}, {x + h * 0.65F, y + h * 0.65F}, tint, 1.0F * scale, 0, line);
            }
        }
        break;
    case Icon::refresh:
        list->PathArcTo(centre, h * 0.7F, 0.6F, 5.6F);
        list->PathStroke(tint, ImDrawFlags_None, line);
        list->AddTriangleFilled({centre.x + h * 0.95F, centre.y - h * 0.05F}, {centre.x + h * 0.35F, centre.y - h * 0.05F},
                                {centre.x + h * 0.62F, centre.y + h * 0.45F}, tint);
        break;
    }
}

/** An invisible button with a hover fill; returns true when pressed. */
bool flat_button(const char* id, ImVec2 at, ImVec2 size, bool selected, float rounding, ImVec4 hoverFill = kControlHovered) {
    ImGui::SetCursorScreenPos(at);
    const bool pressed = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    if (selected || hovered) {
        ImGui::GetWindowDrawList()->AddRectFilled(at, {at.x + size.x, at.y + size.y},
                                                  colour(selected ? kControl : with_alpha(hoverFill, 0.85F)), rounding);
    }
    return pressed;
}

void corners(ImDrawList* list, ImVec2 at, ImVec2 end, ImU32 edge, float scale) {
    const float arm = 7.0F * scale;
    const float line = 1.5F * scale;
    list->AddLine(at, {at.x + arm, at.y}, edge, line);
    list->AddLine(at, {at.x, at.y + arm}, edge, line);
    list->AddLine({end.x, at.y}, {end.x - arm, at.y}, edge, line);
    list->AddLine({end.x, at.y}, {end.x, at.y + arm}, edge, line);
    list->AddLine({at.x, end.y}, {at.x + arm, end.y}, edge, line);
    list->AddLine({at.x, end.y}, {at.x, end.y - arm}, edge, line);
    list->AddLine(end, {end.x - arm, end.y}, edge, line);
    list->AddLine(end, {end.x, end.y - arm}, edge, line);
}

/** A dark button framed by four gold corner brackets. */
bool bracket_button(const char* label, ImVec2 at, const Assets& assets, float scale, bool enabled = true) {
    ImFont* font = assets.caption;
    const float size = font->LegacySize;
    const float tracking = 1.2F * scale;
    const ImVec2 text{tracked_width(font, size, label, tracking), size};
    const ImVec2 box{text.x + 30.0F * scale, 34.0F * scale};
    ImGui::SetCursorScreenPos(at);
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(label, box);
    ImGui::EndDisabled();
    const bool hovered = enabled && ImGui::IsItemHovered();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 end{at.x + box.x, at.y + box.y};
    list->AddRectFilled(at, end, colour(hovered ? kControlHovered : with_alpha(kControl, 0.9F)));
    const ImU32 edge = colour(enabled ? kAccent : kMutedText);
    corners(list, at, end, edge, scale);
    tracked_text(list, font, size, {at.x + (box.x - text.x) * 0.5F, at.y + (box.y - size) * 0.5F},
                 colour(enabled ? kAccentHovered : kMutedText), label, tracking);
    return pressed;
}

[[nodiscard]] float bracket_width(const char* label, const Assets& assets, float scale) {
    return tracked_width(assets.caption, assets.caption->LegacySize, label, 1.2F * scale) + 30.0F * scale;
}


/** A rounded tag with a coloured dot. */
float tag(ImDrawList* list, ImVec2 at, const char* text, ImVec4 dot, const Assets& assets, float scale) {
    ImFont* font = assets.body;
    const float size = font->LegacySize * 0.86F;
    const ImVec2 textSize = font->CalcTextSizeA(size, FLT_MAX, 0.0F, text);
    const float height = 28.0F * scale;
    const float width = textSize.x + 36.0F * scale;
    list->AddRectFilled(at, {at.x + width, at.y + height}, colour(with_alpha(kControl, 0.85F)), height * 0.5F);
    list->AddRect(at, {at.x + width, at.y + height}, colour(kBorder), height * 0.5F, 0, 1.0F * scale);
    list->AddCircleFilled({at.x + 15.0F * scale, at.y + height * 0.5F}, 3.2F * scale, colour(dot));
    list->AddText(font, size, {at.x + 25.0F * scale, at.y + (height - textSize.y) * 0.5F}, colour(kText), text);
    return width;
}

constexpr ImVec4 kWarn{0.95F, 0.72F, 0.30F, 1.0F};

[[nodiscard]] std::string initial_of(const std::string& name) {
    if (name.empty()) {
        return "?";
    }
    const unsigned char first = static_cast<unsigned char>(name.front());
    return std::string(1, static_cast<char>(first < 0x80 ? std::toupper(first) : first));
}

void avatar(ImDrawList* list, ImVec2 centre, float radius, const std::string& name, const Assets& assets) {
    if (assets.avatar != ImTextureID{}) {
        list->AddImageRounded(ImTextureRef(assets.avatar), {centre.x - radius, centre.y - radius},
                              {centre.x + radius, centre.y + radius}, {0, 0}, {1, 1}, IM_COL32_WHITE, radius);
        list->AddCircle(centre, radius, colour(kAccentHovered), 0, 1.0F);
        return;
    }
    list->AddCircleFilled(centre, radius, colour(kAccent));
    list->AddCircle(centre, radius, colour(kAccentHovered), 0, 1.0F);
    const std::string letter = initial_of(name);
    ImFont* font = assets.strong;
    const float size = radius * 1.15F;
    const ImVec2 text = font->CalcTextSizeA(size, FLT_MAX, 0.0F, letter.c_str());
    list->AddText(font, size, {centre.x - text.x * 0.5F, centre.y - text.y * 0.5F}, colour(kInkOnGold), letter.c_str());
}

/** One row of the Expansions and Installation pages: a heading, a detail line and an optional button on the right. */
bool info_row(const char* id, const char* heading, const std::string& detail, ImVec4 dot, const char* button,
              const Assets& assets, float scale, float width) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    const float height = 58.0F * scale;
    list->AddRectFilled(at, {at.x + width, at.y + height}, colour(with_alpha(kWindow, 0.75F)), 4.0F * scale);
    list->AddRect(at, {at.x + width, at.y + height}, colour(kBorder), 4.0F * scale, 0, 1.0F * scale);
    list->AddCircleFilled({at.x + 18.0F * scale, at.y + 21.0F * scale}, 3.5F * scale, colour(dot));
    list->AddText(assets.strong, assets.strong->LegacySize, {at.x + 32.0F * scale, at.y + 10.0F * scale}, colour(kText), heading);
    list->AddText(assets.body, assets.body->LegacySize * 0.86F, {at.x + 32.0F * scale, at.y + 33.0F * scale},
                  colour(kMutedText), detail.c_str());
    bool pressed = false;
    if (button != nullptr) {
        ImGui::PushID(id);
        const float buttonWidth = bracket_width(button, assets, scale);
        pressed = bracket_button(button, {at.x + width - buttonWidth - 12.0F * scale, at.y + 12.0F * scale}, assets, scale);
        ImGui::PopID();
    }
    ImGui::SetCursorScreenPos({at.x, at.y + height + 8.0F * scale});
    ImGui::Dummy({width, 0.0F});
    return pressed;
}

/** The account menu that opens from the sidebar profile. */
void account_menu(const Snapshot& state, const Assets& assets, float scale, Actions& actions) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14.0F * scale, 14.0F * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 1.0F * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0F);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(16, 21, 40, 252));
    if (ImGui::BeginPopup("account")) {
        const bool known = state.phase == CheckPhase::done;
        const std::string name = known ? state.report.personaName : std::string(tr("Sin comprobar", "Not verified"));
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        avatar(list, {at.x + 20.0F * scale, at.y + 20.0F * scale}, 20.0F * scale, name, assets);
        list->PushClipRect(at, {at.x + 258 * scale, at.y + 48 * scale}, true);
        list->AddText(assets.strong, assets.strong->LegacySize, {at.x + 52.0F * scale, at.y + 2.0F * scale}, colour(kText), name.c_str());
        const std::string sub = known ? "SteamID …" + state.report.steamIdTail : std::string(tr("Abre Steam y verifica tu cuenta", "Open Steam and verify your account"));
        list->AddText(assets.body, assets.body->LegacySize * 0.82F, {at.x + 52.0F * scale, at.y + 24.0F * scale},
                      colour(kMutedText), sub.c_str());
        list->PopClipRect();
        ImGui::Dummy({258.0F * scale, 48.0F * scale});
        const auto badges = ImGui::GetCursorScreenPos();
        const float w = tag(list, badges, known ? tr("Conectado", "Connected") : "Steam", known ? kGood : kWarn, assets, scale);
        if (!state.installedRelease.empty()) {
            tag(list, {badges.x + w + 7 * scale, badges.y}, ("Solstice " + state.solsticeVersion).c_str(),
                kAccentHovered, assets, scale);
        }
        ImGui::Dummy({258 * scale, 30 * scale});
        ImGui::Separator();
        std::size_t owned = 0;
        for (const bool met : state.report.requirements) {
            owned += met ? 1U : 0U;
        }
        const std::string expansions = known ? std::to_string(owned) + tr(" de ", " of ") + std::to_string(std::size(kRequirements)) + tr(" necesarias", " required")
                                             : std::string(tr("Sin comprobar", "Not verified"));
        const auto item = [&](Icon icon, const char* label, const char* detail = nullptr) {
            const auto start = ImGui::GetCursorScreenPos();
            const float h = (detail ? 48 : 30) * scale;
            ImGui::PushID(label);
            const bool clicked = ImGui::Selectable("##account-row", false, 0, {0, h});
            ImGui::PopID();
            draw_icon(list, icon, {start.x + 16 * scale, start.y + h / 2}, 16 * scale, colour(kMutedText), scale);
            list->AddText(assets.strong, 17 * scale, {start.x + 36 * scale, start.y + 6 * scale}, colour(kText), label);
            if (detail) {
                list->AddText(assets.body, 15 * scale, {start.x + 36 * scale, start.y + 25 * scale}, colour(kMutedText), detail);
            }
            return clicked;
        };
        if (item(Icon::box, tr("Mis expansiones", "My expansions"), expansions.c_str())) {
            g_tab = Tab::expansions;
        }
        if (item(Icon::settings, tr("Ajustes", "Settings"))) {
            g_tab = Tab::settings;
        }
        if (item(Icon::folder, tr("Cambiar carpeta del juego", "Change game folder"))) {
            actions.chooseFolder = true;
        }
        ImGui::Separator();
        ImGui::BeginDisabled(state.phase == CheckPhase::running);
        ImGui::BeginDisabled(state.gameRunning);
        if (ImGui::Selectable(known ? tr("Cambiar de cuenta en Steam…", "Switch Steam accounts…") : tr("Iniciar sesión en Steam…", "Sign in to Steam…"),
                              false, 0, {0.0F, 24.0F * scale})) {
            actions.steamLogin = true;
        }
        ImGui::BeginDisabled(!known);
        ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(255, 183, 207, 255));
        if (ImGui::Selectable(tr("Cerrar sesión en Steam…", "Sign out of Steam…"), false, 0, {0.0F, 24.0F * scale})) {
            actions.steamLogout = true;
        }
        ImGui::PopStyleColor();
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        if (state.gameRunning) {
            ImGui::TextDisabled(tr("Cierra el juego para cambiar de cuenta.", "Close the game to switch accounts."));
        }
        if (ImGui::Selectable(tr("Verificar cuenta de Steam", "Verify Steam account"), false, 0, {0.0F, 24.0F * scale})) {
            actions.retry = true;
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void draw_title_bar(float scale, ImVec2 origin, float width, Actions& actions) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 button{44.0F * scale, kTitleBar * scale};
    const float closeX = origin.x + width - button.x;
    if (flat_button("##close", {closeX, origin.y}, button, false, 0.0F, {0.70F, 0.20F, 0.18F, 1.0F})) {
        g_closeTime = ImGui::GetTime();
    }
    draw_icon(list, Icon::close, {closeX + button.x * 0.5F, origin.y + button.y * 0.5F}, 12.0F * scale, colour(kText), scale);
    const float minX = closeX - button.x;
    if (flat_button("##min", {minX, origin.y}, button, false, 0.0F)) {
        actions.minimize = true;
    }
    draw_icon(list, Icon::minimize, {minX + button.x * 0.5F, origin.y + button.y * 0.5F}, 12.0F * scale, colour(kText), scale);
    // Pressing on the rest of the bar moves the window.
    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton("##drag", {minX - origin.x, kTitleBar * scale});
    if (ImGui::IsItemActivated()) {
        actions.drag = true;
    }
}

void navigation(const Snapshot& state, const Assets& assets, float scale, ImVec2 origin, float width, Actions& actions) {
    auto* list = ImGui::GetWindowDrawList();
    const float right = origin.x + width - 16 * scale;
    if (assets.logo) {
        list->AddImage(ImTextureRef(assets.logo), {origin.x + 16 * scale, origin.y + 10 * scale},
                       {origin.x + 38 * scale, origin.y + 32 * scale});
    }
    list->AddText(assets.strong, 17 * scale, {origin.x + 45 * scale, origin.y + 14 * scale}, colour(kText), "Solstice");
    if (!state.installedRelease.empty()) {
        list->AddText(assets.body, 15 * scale, {origin.x + 110 * scale, origin.y + 15 * scale},
                      colour(kMutedText), ("v" + state.solsticeVersion).c_str());
    }
    const float y = origin.y + 48 * scale;
    struct Link { Tab tab; Icon icon; const char* title; };
    const Link links[] = {{Tab::play, Icon::play, tr("Jugar", "Play")},
                          {Tab::campaigns, Icon::folder, tr("Campañas", "Campaigns")},
                          {Tab::news, Icon::list, tr("Noticias", "News")},
                          {Tab::install, Icon::box, tr("Versiones", "Builds")}};
    const float gap = 52 * scale;
    float total = 8 * scale;
    for (const auto& link : links) {
        total += gap + ImGui::CalcTextSize(link.title).x;
    }
    const ImVec2 a{origin.x + 16 * scale, y};
    const ImVec2 b{a.x + total, y + 40 * scale};
    list->AddRectFilled(a, b, IM_COL32(14, 17, 22, 220), 6 * scale);
    list->AddRect(a, b, colour(kBorder), 6 * scale);
    float x = a.x + 4 * scale;
    for (const auto& link : links) {
        const float w = gap + ImGui::CalcTextSize(link.title).x;
        if (flat_button(link.title, {x, y + 4 * scale}, {w, 32 * scale}, g_tab == link.tab, 4 * scale)) {
            g_tab = link.tab;
            g_confirmRemove.clear();
        }
        const auto tint = colour(g_tab == link.tab ? kAccentHovered : ImGui::IsItemHovered() ? kText : kMutedText);
        draw_icon(list, link.icon, {x + 21 * scale, y + 20 * scale}, 13 * scale, tint, scale);
        list->AddText(assets.strong, 17 * scale, {x + 36 * scale, y + 11 * scale}, tint, link.title);
        x += w;
    }
    const bool known = state.phase == CheckPhase::done;
    const std::string name = known ? state.report.personaName : "Steam";
    const float profileWidth = std::clamp(ImGui::CalcTextSize(name.c_str()).x + 72 * scale, 106 * scale, 238 * scale);
    const float profile = right - profileWidth;
    const ImVec2 mods{profile - 48 * scale, y};
    list->AddCircleFilled({mods.x + 20 * scale, y + 20 * scale}, 20 * scale, colour(with_alpha(kControl, 0.65F)));
    if (flat_button("##mods", mods, {40 * scale, 40 * scale}, g_tab == Tab::mods, 20 * scale)) {
        g_tab = Tab::mods;
        g_confirmRemove.clear();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Mods");
    }
    draw_icon(list, Icon::grid, {mods.x + 20 * scale, y + 20 * scale}, 16 * scale, colour(kMutedText), scale);
    const ImVec2 end{right, y + 40 * scale};
    list->AddRectFilled({profile, y}, end, colour(with_alpha(kControl, 0.65F)), 20 * scale);
    list->AddRect({profile, y}, end, colour(kBorder), 20 * scale);
    if (flat_button("##account", {profile, y}, {profileWidth, 40 * scale}, false, 20 * scale)) {
        ImGui::OpenPopup("account");
    }
    avatar(list, {profile + 21 * scale, y + 20 * scale}, 15 * scale, name, assets);
    list->PushClipRect({profile, y}, {right - 27 * scale, end.y}, true);
    list->AddText(assets.strong, 17 * scale, {profile + 44 * scale, y + 11 * scale}, colour(kText), name.c_str());
    list->PopClipRect();
    draw_icon(list, Icon::chevron, {right - 17 * scale, y + 20 * scale}, 11 * scale, colour(kMutedText), scale);
    ImGui::SetNextWindowPos({right, end.y + 8 * scale}, ImGuiCond_Always, {1, 0});
    account_menu(state, assets, scale, actions);
}

// Geometric lettering with clipped corners, drawn at the current DPI.
void wordmark(ImDrawList* list, ImVec2 at, float scale) {
    const auto stroke = [&](std::initializer_list<ImVec2> points, bool closed = false) {
        list->PathClear();
        for (const auto p : points) {
            list->PathLineTo({at.x + p.x * scale, at.y + p.y * scale});
        }
        list->PathStroke(colour(kText), closed ? ImDrawFlags_Closed : ImDrawFlags_None, 7 * scale);
    };
    for (char letter : std::string_view("SOLSTICE")) {
        switch (letter) {
        case 'S': stroke({{51, 4}, {12, 4}, {4, 12}, {4, 32}, {12, 40}, {43, 40}, {51, 48}, {51, 69}, {43, 77}, {4, 77}}); break;
        case 'O': stroke({{13, 4}, {42, 4}, {51, 13}, {51, 68}, {42, 77}, {13, 77}, {4, 68}, {4, 13}}, true); break;
        case 'L': stroke({{4, 1}, {4, 77}, {51, 77}}); break;
        case 'T': stroke({{0, 4}, {56, 4}}); stroke({{28, 4}, {28, 80}}); break;
        case 'I': stroke({{4, 1}, {4, 80}}); at.x -= 46 * scale; break;
        case 'C': stroke({{51, 4}, {13, 4}, {4, 13}, {4, 68}, {13, 77}, {51, 77}}); break;
        case 'E': stroke({{51, 4}, {4, 4}, {4, 77}, {51, 77}}); stroke({{4, 40}, {44, 40}}); break;
        }
        at.x += 85 * scale;
    }
}

void draw_play(const Snapshot& state, const Assets& assets, float scale, ImVec2 at, ImVec2 size, Actions& actions) {
    auto* list = ImGui::GetWindowDrawList();
    const float left = at.x + 62 * scale;
    const float right = at.x + size.x - 38 * scale;
    const auto welcome = tr("Te damos la bienvenida,", "Welcome back,");
    const auto& name = state.report.personaName;
    if (state.phase == CheckPhase::done && !name.empty()) {
        const float label = assets.body->CalcTextSizeA(15 * scale, FLT_MAX, 0, welcome).x;
        list->AddText(assets.body, 15 * scale, {right - label, at.y + 124 * scale}, colour(kMutedText), welcome);
        const float w = assets.strong->CalcTextSizeA(21 * scale, FLT_MAX, 0, name.c_str()).x;
        list->PushClipRect({right - 420 * scale, at.y}, {right, at.y + 190 * scale}, true);
        list->AddText(assets.strong, 21 * scale, {right - w, at.y + 144 * scale}, colour(kText), name.c_str());
        list->PopClipRect();
    }
    tracked_text(list, assets.strong, 14 * scale, {left, at.y + 247 * scale}, colour(kAccentHovered),
                 tr("DESTINY 2  ·  TEMPORADA DE LOS VISITANTES", "DESTINY 2  ·  SEASON OF ARRIVALS"), 1.75F * scale);
    wordmark(list, {left + 4 * scale, at.y + 282 * scale}, scale);
    float x = left;
    const float y = at.y + 403 * scale;
    const auto chip = [&](const char* text, ImVec4 dot, Tab page) {
        const float w = tag(list, {x, y}, text, dot, assets, scale);
        ImGui::SetCursorScreenPos({x, y});
        ImGui::PushID(text);
        if (ImGui::InvisibleButton("##status", {w, 28 * scale})) {
            g_tab = page;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        ImGui::PopID();
        x += w + 9 * scale;
    };
    chip(state.gameFound ? tr("Juego localizado", "Client in game folder") : tr("Elegir carpeta", "Choose folder"),
         state.gameFound ? kGood : kWarn, Tab::install);
    const bool verified = state.phase == CheckPhase::done;
    chip(verified ? tr("Steam conectado", "Steam connected") : tr("Steam sin verificar", "Steam not verified"),
         verified ? kAccentHovered : kWarn, Tab::settings);
    const bool met = verified && state.report.meets_requirements();
    chip(!verified ? tr("Sin comprobar", "Not verified") : met ? tr("Expansiones verificadas", "Expansions verified")
                                                              : tr("Faltan expansiones", "Missing expansions"),
         met ? kGood : kWarn, Tab::expansions);
    const bool update = state.updatePhase == UpdatePhase::available;
    const bool failed = state.updatePhase == UpdatePhase::failed;
    const bool installed = !state.installedRelease.empty();
    chip(update ? tr("Actualización disponible", "Update available")
                : failed ? tr("Servidor no disponible", "Update server unreachable")
                : installed ? tr("Solstice instalado", "Solstice installed") : tr("Sin instalar", "Not installed"),
         update || failed || !installed ? kWarn : kGood, Tab::install);
    if (state.gameFound && state.campaignContent.issue(3) != campaigns::files.size()) {
        chip(tr("Revisar Nueva Luz", "Check New Light"), kWarn, Tab::campaigns);
    }

    const float barHeight = 90 * scale;
    const ImVec2 bar{at.x + 26 * scale, at.y + size.y - barHeight - 46 * scale};
    const ImVec2 barEnd{at.x + size.x - 26 * scale, bar.y + barHeight};
    list->AddRectFilled(bar, barEnd, IM_COL32(2, 5, 9, 223));
    list->AddRect(bar, barEnd, colour(kBorder));
    const std::string reason = blocked_reason(state);
    const bool playable = Model::can_play(state);
    const char* heading = !state.gameFound ? tr("Localiza Destiny 2", "Locate Destiny 2") : playable ? tr("Listo para jugar", "Ready to play")
                          : state.phase == CheckPhase::running || state.phase == CheckPhase::idle ? tr("Comprobando", "Checking")
                                                                                                   : tr("No disponible", "Unavailable");
    list->AddText(assets.strong, assets.strong->LegacySize, {bar.x + 20.0F * scale, bar.y + 16.0F * scale}, colour(kText), heading);
    const std::string detail = !state.launchError.empty() ? state.launchError
                               : playable ? "Project Solstice " + state.solsticeVersion + "  ·  Destiny 2"
                                          : reason;
    list->AddText(assets.body, assets.body->LegacySize * 0.86F, {bar.x + 20.0F * scale, bar.y + 40.0F * scale},
                  colour(state.launchError.empty() ? kMutedText : kBad), detail.c_str(), nullptr, 775 * scale);
    const ImVec2 button{194.0F * scale, 56.0F * scale};
    const ImVec2 buttonAt{barEnd.x - 20.0F * scale - button.x, bar.y + (barHeight - button.y) * 0.5F};
    const float trackY = bar.y + 68 * scale;
    const float trackEnd = buttonAt.x - 22 * scale;
    list->AddRectFilled({bar.x + 20 * scale, trackY}, {trackEnd, trackY + 4 * scale}, IM_COL32(23, 25, 30, 255));
    if (state.phase == CheckPhase::running || state.updatePhase == UpdatePhase::downloading) {
        const float t = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.6F, 1.0F);
        const float leftEdge = bar.x + 20 * scale;
        const float length = trackEnd - leftEdge;
        list->AddRectFilled({leftEdge + length * std::max(0.0F, t * 1.3F - 0.3F), trackY},
                            {leftEdge + length * std::min(1.0F, t * 1.3F), trackY + 4 * scale}, colour(kAccent));
    }
    ImGui::SetCursorScreenPos(buttonAt);
    const bool choose = !state.gameFound && !state.gameRunning;
    const bool pending = state.phase == CheckPhase::awaitingSteam;
    const bool retry = !choose && !state.gameRunning && (pending || state.phase == CheckPhase::failed);
    const bool expansions = !choose && !state.gameRunning && state.phase == CheckPhase::done && !state.report.meets_requirements();
    const bool install = !choose && !state.gameRunning && !retry && !expansions && state.installedRelease.empty();
    const bool enabled = playable || choose || retry || expansions || install;
    const char* label = choose ? tr("CARPETA", "FOLDER") : retry ? (pending ? tr("VERIFICAR", "VERIFY") : tr("REINTENTAR", "RETRY")) : expansions ? tr("VER DLC", "VIEW DLC")
                        : install ? tr("INSTALACIÓN", "INSTALL") : tr("JUGAR", "PLAY");
    ImGui::BeginDisabled(!enabled);
    if (ImGui::InvisibleButton("##play", button)) {
        if (choose) {
            actions.chooseFolder = true;
        } else if (retry) {
            actions.retry = true;
        } else if (expansions || install) {
            g_tab = expansions ? Tab::expansions : Tab::install;
        } else {
            actions.play = playable;
        }
    }
    ImGui::EndDisabled();
    const bool hovered = enabled && ImGui::IsItemHovered();
    if (hovered) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    const ImVec2 buttonEnd{buttonAt.x + button.x, buttonAt.y + button.y};
    list->AddRectFilled(buttonAt, buttonEnd, colour(!enabled ? kControl : hovered ? kAccentHovered : kAccent));
    const ImU32 ink = colour(enabled ? kInkOnGold : kMutedText);
    const float labelWidth = tracked_width(assets.button, assets.button->LegacySize, label, 1.4F * scale);
    const float startX = buttonAt.x + (button.x - 22 * scale - labelWidth) * 0.5F;
    const Icon icon = choose ? Icon::folder : retry ? Icon::refresh : expansions ? Icon::box : install ? Icon::list : Icon::play;
    draw_icon(list, icon, {startX + 5 * scale, buttonAt.y + button.y * 0.5F}, 12 * scale, ink, scale);
    tracked_text(list, assets.button, assets.button->LegacySize,
                 {startX + 22 * scale, buttonAt.y + (button.y - assets.button->LegacySize) * 0.5F}, ink, label, 1.4F * scale);
}

void section_heading(const char* text, const Assets& assets, float scale) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    tracked_text(ImGui::GetWindowDrawList(), assets.caption, assets.caption->LegacySize, at, colour(kMutedText), text, 1.6F * scale);
    ImGui::Dummy({0.0F, assets.caption->LegacySize + 10.0F * scale});
}

void draw_expansions(const Snapshot& state, const Assets& assets, float scale, float width) {
    const bool known = state.phase == CheckPhase::done;

    if (!known && state.phase == CheckPhase::failed) {
        ImGui::TextWrapped("%s", describe(state.failure));
    }
    section_heading(tr("NECESARIAS PARA JUGAR", "REQUIRED TO PLAY"), assets, scale);
    for (std::size_t index = 0; index < std::size(kRequirements); ++index) {
        const bool met = known && index < state.report.requirements.size() && state.report.requirements.at(index);
        info_row(kRequirements[index].name, kRequirements[index].name,
                 !known ? std::string(tr("Sin comprobar", "Not verified")) : met ? std::string(tr("En tu biblioteca", "In your library")) : std::string(tr("No la tienes: cómprala en Steam y reintenta", "Not owned. Purchase on Steam and retry.")),
                 !known ? kMutedText : met ? kGood : kBad, nullptr, assets, scale, width);
    }
    if (known && !state.report.dlc.empty()) {
        ImGui::Dummy({0.0F, 6.0F * scale});
        section_heading(tr("OTRO CONTENIDO DE TU CUENTA", "OTHER CONTENT ON YOUR ACCOUNT"), assets, scale);
        std::vector<DlcEntry> entries = state.report.dlc;
        std::stable_sort(entries.begin(), entries.end(), [](const DlcEntry& a, const DlcEntry& b) { return a.owned && !b.owned; });
        for (const DlcEntry& entry : entries) {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImDrawList* list = ImGui::GetWindowDrawList();
            list->AddCircleFilled({at.x + 18.0F * scale, at.y + 10.0F * scale}, 3.0F * scale, colour(entry.owned ? kGood : kMutedText));
            list->PushClipRect(at, {at.x + width - 130 * scale, at.y + 24 * scale}, true);
            list->AddText(assets.body, assets.body->LegacySize * 0.9F, {at.x + 32.0F * scale, at.y}, colour(kText), entry.name.c_str());
            list->PopClipRect();
            const char* owned = entry.owned ? tr("En tu biblioteca", "In your library") : tr("No la tienes", "Not owned");
            const float ownedWidth = assets.body->CalcTextSizeA(assets.body->LegacySize * 0.82F, FLT_MAX, 0.0F, owned).x;
            list->AddText(assets.body, assets.body->LegacySize * 0.82F, {at.x + width - ownedWidth - 12.0F * scale, at.y + 1.0F * scale},
                          colour(kMutedText), owned);
            ImGui::Dummy({width, 24.0F * scale});
        }
    }
}

[[nodiscard]] std::string size_text(std::uint64_t bytes) {
    char text[32]{};
    if (bytes >= 1024ULL * 1024ULL) {
        std::snprintf(text, sizeof(text), "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
    } else {
        std::snprintf(text, sizeof(text), "%llu KB", static_cast<unsigned long long>((bytes + 1023ULL) / 1024ULL));
    }
    return text;
}

/** An on/off switch; returns true when clicked. */
bool toggle_switch(const char* id, ImVec2 at, bool on, bool enabled, float scale) {
    const ImVec2 size{40.0F * scale, 22.0F * scale};
    ImGui::SetCursorScreenPos(at);
    ImGui::BeginDisabled(!enabled);
    const bool pressed = ImGui::InvisibleButton(id, size);
    ImGui::EndDisabled();
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float radius = size.y * 0.5F;
    const ImVec4 track = on ? kAccent : kControlHovered;
    list->AddRectFilled(at, {at.x + size.x, at.y + size.y}, colour(enabled ? track : with_alpha(track, 0.45F)), radius);
    const float knobX = on ? at.x + size.x - radius : at.x + radius;
    list->AddCircleFilled({knobX, at.y + radius}, radius - 3.0F * scale, colour(on ? kInkOnGold : kText));
    return pressed;
}

void draw_mods(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const bool locked = state.gameRunning || state.modBusy || !state.gameFound;
    static std::string pendingId;
    static bool removing = false;
    static bool hideWarning = false;
    bool requestWarning = false;

    // Filters on the left, actions on the right.
    std::size_t counts[4]{state.mods.size(), 0, 0, 0};
    for (const mods::Mod& mod : state.mods) {
        counts[mod.category == mods::Category::weapon ? 1 : mod.category == mods::Category::map ? 2 : 3] += 1;
    }
    const char* names[] = {tr("Todos", "All"), tr("Armas", "Weapons"), tr("Mapas", "Maps"), tr("Otros", "Other")};
    ImVec2 at = ImGui::GetCursorScreenPos();
    float x = at.x;
    for (int index = 0; index < 4; ++index) {
        const std::string label = std::string(names[index]) + "  " + std::to_string(counts[index]);
        const float labelWidth = assets.body->CalcTextSizeA(assets.body->LegacySize * 0.9F, FLT_MAX, 0.0F, label.c_str()).x;
        const ImVec2 size{labelWidth + 24.0F * scale, 30.0F * scale};
        const bool selected = g_modFilter == index;
        ImGui::PushID(index);
        if (flat_button("##filter", {x, at.y}, size, selected, size.y * 0.5F)) {
            g_modFilter = index;
            g_confirmRemove.clear();
        }
        ImGui::PopID();
        list->AddRect({x, at.y}, {x + size.x, at.y + size.y}, colour(selected ? kAccent : kBorder), size.y * 0.5F, 0, 1.0F * scale);
        list->AddText(assets.body, assets.body->LegacySize * 0.9F, {x + 12.0F * scale, at.y + 6.0F * scale},
                      colour(selected ? kText : kMutedText), label.c_str());
        x += size.x + 6.0F * scale;
    }
    float right = at.x + width;
    for (const auto& [label, flag] : {std::pair{tr("CARPETA", "FOLDER"), &actions.openMods}, std::pair{tr("DESDE CARPETA", "FROM FOLDER"), &actions.modInstallFolder},
                                      std::pair{tr("INSTALAR ZIP", "INSTALL ZIP"), &actions.modInstallZip}}) {
        const float buttonWidth = bracket_width(label, assets, scale);
        right -= buttonWidth;
        const bool installing = flag != &actions.openMods;
        if (bracket_button(label, {right, at.y - 2.0F * scale}, assets, scale, !(installing && locked) && state.gameFound)) {
            *flag = true;
        }
        right -= 8.0F * scale;
    }
    ImGui::SetCursorScreenPos({at.x, at.y + 44.0F * scale});
    ImGui::Dummy({width, 0.0F});

    // The last result, or why nothing can change now.
    std::string notice = state.modMessage;
    bool noticeError = state.modMessageIsError;
    if (notice.empty() && state.gameRunning) {
        notice = tr("Destiny 2 está abierto: los mods se pueden ver pero no cambiar hasta cerrarlo.", "Close Destiny 2 to make changes to your mods.");
        noticeError = true;
    } else if (notice.empty()) {
        notice = tr("Los cambios se aplican la próxima vez que abras el juego. Nada se borra: lo desactivado y lo quitado se guarda.", "Changes take effect the next time you start the game. Disabled and removed mods are kept for recovery.");
    }
    ImGui::PushStyleColor(ImGuiCol_Text, noticeError ? kBad : kMutedText);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextWrapped("%s", notice.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::Dummy({0.0F, 4.0F * scale});

    if (!state.gameFound) {
        ImGui::TextDisabled(tr("Elige primero la carpeta del juego.", "Choose the game folder first."));
        return;
    }
    bool any = false;
    for (const mods::Mod& mod : state.mods) {
        const int group = mod.category == mods::Category::weapon ? 1 : mod.category == mods::Category::map ? 2 : 3;
        if (g_modFilter != 0 && g_modFilter != group) {
            continue;
        }
        if (g_search.IsActive() && !g_search.PassFilter((mod.name + " " + mod.authors + " " + mod.id).c_str())) {
            continue;
        }
        any = true;
        const ImVec2 row = ImGui::GetCursorScreenPos();
        const float height = 66.0F * scale;
        list->AddRectFilled(row, {row.x + width, row.y + height}, colour(with_alpha(kWindow, 0.75F)), 4.0F * scale);
        list->AddRect(row, {row.x + width, row.y + height}, colour(mod.enabled ? with_alpha(kAccent, 0.45F) : kBorder), 4.0F * scale, 0,
                      1.0F * scale);
        list->AddCircleFilled({row.x + 18.0F * scale, row.y + 22.0F * scale}, 3.5F * scale, colour(mod.enabled ? kGood : kMutedText));
        list->PushClipRect(row, {row.x + width - 212.0F * scale, row.y + height}, true);
        list->AddText(assets.strong, assets.strong->LegacySize, {row.x + 32.0F * scale, row.y + 10.0F * scale}, colour(kText),
                      mod.name.c_str());
        float tagX = row.x + 32.0F * scale
                     + assets.strong->CalcTextSizeA(assets.strong->LegacySize, FLT_MAX, 0.0F, mod.name.c_str()).x + 10.0F * scale;
        const ImVec4 tagColour = mod.category == mods::Category::weapon ? kAccent
                                 : mod.category == mods::Category::map  ? ImVec4{0.45F, 0.62F, 0.95F, 1.0F}
                                                                        : kMutedText;
        const char* category = mods::category_label(mod.category);
        const float tagWidth = tracked_width(assets.caption, assets.caption->LegacySize, category, 1.0F * scale) + 14.0F * scale;
        list->AddRect({tagX, row.y + 12.0F * scale}, {tagX + tagWidth, row.y + 30.0F * scale}, colour(tagColour), 9.0F * scale, 0,
                      1.0F * scale);
        tracked_text(list, assets.caption, assets.caption->LegacySize, {tagX + 7.0F * scale, row.y + 14.0F * scale},
                     colour(tagColour), category, 1.0F * scale);
        tagX += tagWidth + 8.0F * scale;
        if (!mod.version.empty()) {
            const std::string version = "v" + mod.version;
            list->AddText(assets.body, assets.body->LegacySize * 0.82F, {tagX, row.y + 13.0F * scale}, colour(kMutedText), version.c_str());
        }
        std::string detail = mod.familyMain                           ? std::string(tr("Generado por Sundial  ·  ", "Generated by Sundial  ·  "))
                             : !mod.family.empty()                     ? std::string(tr("Hecho con Sundial, va con Parhelion  ·  ", "Made with Sundial, part of Parhelion  ·  "))
                             : mod.authors.empty()                     ? std::string()
                                                                       : tr("por ", "by ") + mod.authors + "  ·  ";
        detail += size_text(mod.bytes);
        if (!mod.dependencies.empty()) {
            detail += mod.familyMain ? tr("  ·  incluye: ", "  ·  includes: ") : tr("  ·  necesita: ", "  ·  requires: ");
            for (std::size_t index = 0; index < mod.dependencies.size(); ++index) {
                std::string dependencyName = mod.dependencies[index];
                for (const mods::Mod& other : state.mods) {
                    if (other.id == dependencyName) {
                        dependencyName = other.name;
                    }
                }
                detail += (index == 0 ? "" : ", ") + dependencyName;
            }
        }
        std::string missing;
        for (const auto& dependency : mod.dependencies) {
            bool on = false;
            std::string dependencyName = dependency;
            for (const mods::Mod& other : state.mods) {
                if (other.id == dependency) {
                    on = other.enabled;
                    dependencyName = other.name;
                }
            }
            if (!on) {
                missing += (missing.empty() ? "" : ", ") + dependencyName;
            }
        }
        const bool broken = !mod.manifestRead || (mod.enabled && !missing.empty());
        if (!mod.manifestRead) {
            detail = tr("mod.json ilegible: Sunrise no lo cargará.", "Unreadable mod.json. Sunrise cannot load this mod.");
        } else if (mod.enabled && !missing.empty()) {
            detail = tr("Sunrise no lo cargará: falta activar ", "Sunrise cannot load this mod. Enable ") + missing + ".";
        }

        list->AddText(assets.body, assets.body->LegacySize * 0.84F, {row.x + 32.0F * scale, row.y + 38.0F * scale},
                      colour(broken ? kBad : kMutedText), detail.c_str());
        list->PopClipRect();

        ImGui::PushID(mod.id.c_str());
        const char* stateLabel = mod.enabled ? tr("Activado", "Enabled") : tr("Desactivado", "Disabled");
        const float stateWidth = assets.body->CalcTextSizeA(assets.body->LegacySize * 0.82F, FLT_MAX, 0.0F, stateLabel).x;
        const float switchX = row.x + width - 72.0F * scale - 40.0F * scale - 10.0F * scale;
        list->AddText(assets.body, assets.body->LegacySize * 0.82F, {switchX - stateWidth - 8.0F * scale, row.y + 13.0F * scale},
                      colour(mod.enabled ? kText : kMutedText), stateLabel);
        const bool member = !mod.family.empty() && !mod.familyMain;
        if (toggle_switch("##switch", {switchX, row.y + 12.0F * scale}, mod.enabled, !locked && !member, scale)) {
            g_confirmRemove.clear();
            if (mod.enabled && !state.hideModWarning) {
                pendingId = mod.id;
                removing = false;
                requestWarning = true;
            } else {
                actions.modToggle = mod.id;
                actions.modEnable = !mod.enabled;
            }
        }
        if (member && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip(tr("Hecho con Sundial: se activa, desactiva y quita junto con Parhelion.", "Made with Sundial. This mod is managed together with Parhelion."));
        }
        // Keep the two-click safeguard when the inventory warning is hidden.
        const bool armed = g_confirmRemove == mod.id;
        ImGui::SetCursorScreenPos({row.x + width - 72.0F * scale, row.y + 8.0F * scale});
        ImGui::BeginDisabled(locked || member);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6.0F * scale, 4.0F * scale});
        if (armed) {
            ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(kBad, 0.85F));
        }
        if (ImGui::Button(armed ? tr("¿Sí?", "Sure?") : tr("Quitar", "Remove"), {64.0F * scale, 0.0F})) {
            if (!state.hideModWarning) {
                pendingId = mod.id;
                removing = true;
                requestWarning = true;
            } else if (armed) {
                actions.modRemove = mod.id;
                g_confirmRemove.clear();
            } else {
                g_confirmRemove = mod.id;
            }
        }
        if (armed) {
            ImGui::PopStyleColor();
        }
        ImGui::PopStyleVar();
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip(member ? tr("Se quita junto con Parhelion.", "Removed together with Parhelion.") : armed ? tr("Pulsa otra vez para quitarlo (se guarda en mods\\.removed).", "Press again to remove (saved in mods\\.removed).") : mod.familyMain ? tr("Quitar Parhelion y todo lo hecho con Sundial (no se borra).", "Remove Parhelion and all Sundial mods. Files are kept.") : tr("Quitar este mod (no se borra).", "Remove this mod. Files are kept."));
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos({row.x, row.y + height + 8.0F * scale});
        ImGui::Dummy({width, 0.0F});
    }
    const char* title = tr("Confirmar cambio de mod", "Confirm mod change");
    if (requestWarning) {
        hideWarning = false;
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowSize({440.0F * scale, 0.0F});
    if (ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto target = std::find_if(state.mods.begin(), state.mods.end(), [](const mods::Mod& mod) {
            return mod.id == pendingId && (removing || mod.enabled);
        });
        if (target == state.mods.end()) {
            ImGui::CloseCurrentPopup();
        } else {
            ImGui::TextWrapped(tr("¿%s %s?", "%s %s?"), removing ? tr("Quitar", "Remove") : tr("Desactivar", "Disable"), target->name.c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("%s", tr(
                "Si tienes equipadas o en el inventario armas u objetos de este mod, "
                "desequípalos o bórralos antes, o el juego fallará con el error chicken al entrar.",
                "If you have weapons or items from this mod equipped or in your inventory, "
                "unequip or delete them first to avoid a chicken error when signing in."));
            ImGui::Checkbox(tr("No volver a mostrar", "Don't show again"), &hideWarning);
            if (ImGui::Button(tr("Cancelar", "Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(locked);
            if (ImGui::Button(removing ? tr("Quitar", "Remove") : tr("Desactivar", "Disable"))) {
                if (removing) {
                    actions.modRemove = pendingId;
                } else {
                    actions.modToggle = pendingId;
                    actions.modEnable = false;
                }
                actions.hideModWarning = hideWarning;
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndDisabled();
        }
        ImGui::EndPopup();
    }
    if (!any) {
        ImGui::Dummy({0.0F, 10.0F * scale});
        ImGui::TextDisabled(state.mods.empty() ? tr("No hay mods instalados. Pulsa INSTALAR ZIP para añadir uno.", "No mods installed. Select INSTALL ZIP to add one.")
                                               : g_search.IsActive() ? tr("No hay coincidencias con estos filtros.", "No matches for these filters.") : tr("No hay mods en esta categoría.", "No mods in this category."));
    }
}

void draw_news(const Assets& assets, float scale, float width) {
    section_heading(tr("NOVEDADES DE SOLSTICE", "SOLSTICE NEWS"), assets, scale);
    info_row("languages", tr("Interfaz bilingüe", "Bilingual interface"),
             tr("Elegí el idioma del launcher y del juego por separado.", "Set the launcher and game languages independently."),
             kAccentHovered, nullptr, assets, scale, width);
    info_row("new-light", tr("Nueva Luz", "New Light"),
             tr("Los personajes nuevos inician la introducción al llegar a órbita.", "New characters start the introduction upon reaching orbit."),
             kAccentHovered, nullptr, assets, scale, width);
    info_row("campaign", tr("Guerra Roja · Experimental", "Red War · Experimental"),
             tr("Aceptá la campaña de Amanda Holliday en la Torre y volvé a órbita.", "Accept the campaign from Amanda Holliday in the Tower and return to orbit."),
             kWarn, nullptr, assets, scale, width);
    if (info_row("release-notes", tr("Actualizaciones", "Updates"), "GitHub  ·  Project Solstice",
                 kGood, tr("VER VERSIONES", "VIEW BUILDS"), assets, scale, width)) {
        g_tab = Tab::install;
    }
}

void expansion_dialog(const Snapshot& state, const Assets& assets, float scale, Actions& actions) {
    if (g_tab == Tab::expansions) {
        g_tab = Tab::play;
        ImGui::OpenPopup("##expansions");
    }
    const auto centre = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(centre, ImGuiCond_Always, {0.5F, 0.5F});
    ImGui::SetNextWindowSize({520 * scale, 650 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {26 * scale, 24 * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, IM_COL32(16, 21, 40, 255));
    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 1, 7, 192));
    if (ImGui::BeginPopupModal("##expansions", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove)) {
        ImGui::PushFont(assets.title, 25 * scale);
        ImGui::TextUnformatted(tr("Tus expansiones", "Your expansions"));
        ImGui::PopFont();
        ImGui::SameLine(462 * scale);
        const auto pos = ImGui::GetCursorScreenPos();
        if (flat_button("##dismiss", pos, {28 * scale, 28 * scale}, false, 0) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            ImGui::CloseCurrentPopup();
        }
        draw_icon(ImGui::GetWindowDrawList(), Icon::close, {pos.x + 14 * scale, pos.y + 14 * scale},
                  12 * scale, colour(kMutedText), scale);
        ImGui::BeginChild("##owned", {0, -74 * scale}, ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground);
        draw_expansions(state, assets, scale, ImGui::GetContentRegionAvail().x - 8 * scale);
        ImGui::EndChild();
        ImGui::Separator();
        const bool known = state.phase == CheckPhase::done;
        const std::string name = known ? state.report.personaName : "Steam";
        const auto foot = ImGui::GetCursorScreenPos();
        auto* list = ImGui::GetWindowDrawList();
        avatar(list, {foot.x + 16 * scale, foot.y + 22 * scale}, 15 * scale, name, assets);
        list->PushClipRect(foot, {foot.x + 250 * scale, foot.y + 50 * scale}, true);
        list->AddText(assets.strong, 17 * scale, {foot.x + 44 * scale, foot.y + 3 * scale}, colour(kText), name.c_str());
        list->AddText(assets.body, 15 * scale, {foot.x + 44 * scale, foot.y + 24 * scale}, colour(kMutedText),
                      known ? "Steam" : tr("Sin comprobar", "Not verified"));
        list->PopClipRect();
        const auto corner = ImGui::GetWindowPos();
        const char* button = known ? tr("VERIFICAR", "VERIFY") : tr("INICIAR SESIÓN", "SIGN IN TO STEAM");
        if (bracket_button(button, {corner.x + 492 * scale - bracket_width(button, assets, scale),
                                    corner.y + 575 * scale}, assets, scale,
                           state.phase != CheckPhase::running && !state.gameRunning)) {
            actions.retry = known;
            actions.steamLogin = !known;
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

void draw_settings(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    const bool known = state.phase == CheckPhase::done;
    const std::string name = known ? state.report.personaName : "Steam";
    const ImVec2 p = ImGui::GetCursorScreenPos();
    auto* list = ImGui::GetWindowDrawList();
    list->AddRectFilled(p, {p.x + width, p.y + 100 * scale}, IM_COL32(18, 23, 38, 190));
    avatar(list, {p.x + 48 * scale, p.y + 50 * scale}, 27 * scale, name, assets);
    list->AddText(assets.strong, 20 * scale, {p.x + 92 * scale, p.y + 22 * scale}, colour(kText), name.c_str());
    tag(list, {p.x + 92 * scale, p.y + 51 * scale}, known ? tr("Steam conectado", "Steam connected")
                                                         : tr("Sin comprobar", "Not verified"), known ? kGood : kWarn, assets, scale);
    const char* session = known ? tr("CERRAR SESIÓN", "SIGN OUT") : tr("INICIAR SESIÓN", "SIGN IN");
    if (bracket_button(session, {p.x + width - bracket_width(session, assets, scale) - 18 * scale, p.y + 33 * scale},
                       assets, scale, !state.gameRunning && state.phase != CheckPhase::running)) {
        actions.steamLogout = known;
        actions.steamLogin = !known;
    }
    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy({width, 116 * scale});
    section_heading(tr("IDIOMAS", "LANGUAGES"), assets, scale);
    const ImVec2 start = ImGui::GetCursorScreenPos();
    info_row("interface-language", tr("Idioma del launcher", "Launcher language"),
             tr("Cambia el idioma del launcher y del instalador.", "Changes the launcher and installer language."),
             kGood, nullptr, assets, scale, width);
    const ImVec2 next = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({start.x + width - 222 * scale, start.y + 13 * scale});
    interface_language_combo(210 * scale, true);
    if (ImGui::BeginPopup("##language-error")) {
        ImGui::TextUnformatted(tr("No se pudo guardar el idioma.", "Could not save language."));
        ImGui::EndPopup();
    }
    ImGui::SetCursorScreenPos(next);
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        info_row("language", tr("Idioma del juego", "Game language"),
                 state.languageError.empty() ? std::string(tr("Se guarda en bin\\x64\\Sunrise\\settings.json y se usa al jugar", "Saved in bin\\x64\\Sunrise\\settings.json and applied at game launch"))
                                             : state.languageError,
                 state.languageError.empty() ? kGood : kBad, nullptr, assets, scale, width);
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const float comboWidth = 210.0F * scale;
        ImGui::SetCursorScreenPos({at.x + width - comboWidth - 12.0F * scale, at.y + 13.0F * scale});
        ImGui::BeginDisabled(state.gameRunning || !state.gameFound);
        if (const int picked = language_combo("##language-settings", state.language, comboWidth); picked >= 0) {
            actions.language = picked;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(after);
    }
    section_heading(tr("NOMBRE EN EL JUEGO", "IN-GAME NAME"), assets, scale);
    {
        const std::string shown = game_player_name(known ? state.report.personaName : std::string(), !state.useSteamName,
                                                   state.customName);
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const std::string hint = !state.nameError.empty() ? state.nameError
                                 : known || !state.useSteamName
                                     ? std::string(tr("Aparecerás como ", "You will appear as ")) + shown
                                     : std::string(tr("Verifica tu cuenta de Steam para usar su nombre.", "Verify your Steam account to use its name."));
        info_row("steam-name", tr("Usar mi nombre de Steam", "Use my Steam name"), hint,
                 !state.nameError.empty() ? kBad : state.useSteamName && !known ? kWarn : kGood, nullptr, assets, scale, width);
        const ImVec2 after = ImGui::GetCursorScreenPos();
        if (toggle_switch("##steam-name", {at.x + width - 58 * scale, at.y + 18 * scale}, state.useSteamName, true, scale)) {
            actions.setPlayerName = true;
            actions.useSteamName = !state.useSteamName;
            actions.customName = state.customName;
        }
        ImGui::SetCursorScreenPos(after);
    }
    if (!state.useSteamName) {
        // The text box keeps what is being typed; it follows the saved name only while it is not being edited.
        static std::array<char, 128> buffer{};
        static std::string synced;
        static bool editing = false;
        if (!editing && synced != state.customName) {
            synced = state.customName;
            buffer.fill('\0');
            synced.copy(buffer.data(), std::min(synced.size(), buffer.size() - 1));
        }
        const ImVec2 at = ImGui::GetCursorScreenPos();
        info_row("custom-name", tr("Nombre personalizado", "Custom name"),
                 tr("Hasta 32 caracteres. Se aplica al pulsar Jugar.", "Up to 32 characters. Applied when you select Play."),
                 kGood, nullptr, assets, scale, width);
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const float boxWidth = 210.0F * scale;
        ImGui::SetCursorScreenPos({at.x + width - boxWidth - 12.0F * scale, at.y + 13.0F * scale});
        ImGui::SetNextItemWidth(boxWidth);
        ImGui::InputTextWithHint("##custom-name", tr("Escribe un nombre", "Type a name"), buffer.data(), buffer.size());
        editing = ImGui::IsItemActive();
        if (ImGui::IsItemDeactivatedAfterEdit()) {
            actions.setPlayerName = true;
            actions.useSteamName = false;
            actions.customName = buffer.data();
        }
        ImGui::SetCursorScreenPos(after);
    }
    section_heading(tr("ACTUALIZACIONES", "UPDATES"), assets, scale);
    const bool editable = state.updatePhase != UpdatePhase::checking && state.updatePhase != UpdatePhase::downloading
                          && state.updatePhase != UpdatePhase::starting;
    actions.preferences = state.updates;
    const auto channelPos = ImGui::GetCursorScreenPos();
    info_row("update-channel", tr("Canal de actualizaciones", "Update channel"),
             state.updates.nightly ? tr("Experimental. Puede contener errores.", "Experimental builds may contain bugs.")
                                   : tr("Versiones estables publicadas.", "Published stable releases."),
             state.updates.nightly ? kWarn : kGood, nullptr, assets, scale, width);
    const auto afterChannel = ImGui::GetCursorScreenPos();
    ImGui::SetCursorScreenPos({channelPos.x + width - 222 * scale, channelPos.y + 13 * scale});
    ImGui::SetNextItemWidth(210 * scale);
    ImGui::BeginDisabled(!editable);
    int pickedChannel = state.updates.nightly ? 1 : 0;
    const char* channels[] = {"Stable", "Nightly"};
    if (ImGui::Combo("##channel", &pickedChannel, channels, 2)) {
        actions.preferences.nightly = pickedChannel == 1;
        actions.changePreferences = true;
    }
    ImGui::EndDisabled();
    ImGui::SetCursorScreenPos(afterChannel);
    const auto startup = ImGui::GetCursorScreenPos();
    info_row("startup", tr("Buscar actualizaciones al iniciar", "Check for updates on startup"),
             tr("Consulta GitHub al abrir el launcher. También puedes buscar en Versiones.", "Check GitHub when launching. Manual checks remain available in Builds."),
             state.checkAtStartup ? kGood : kMutedText, nullptr, assets, scale, width);
    const auto afterStartup = ImGui::GetCursorScreenPos();
    if (toggle_switch("##check-startup", {startup.x + width - 58 * scale, startup.y + 18 * scale},
                      state.checkAtStartup, true, scale)) {
        actions.toggleStartupCheck = true;
    }
    ImGui::SetCursorScreenPos(afterStartup);
    const auto preference = [&](const char* id, const char* title, const char* hint, bool& enabled) {
        const auto pos = ImGui::GetCursorScreenPos();
        info_row(id, title, hint, enabled ? kGood : kMutedText, nullptr, assets, scale, width);
        const auto next = ImGui::GetCursorScreenPos();
        if (toggle_switch(id, {pos.x + width - 58 * scale, pos.y + 18 * scale}, enabled, editable, scale)) {
            enabled = !enabled;
            actions.changePreferences = true;
        }
        ImGui::SetCursorScreenPos(next);
    };
    preference("##auto-download", tr("Descargar automáticamente", "Download automatically"),
               tr("Prepara la actualización. Tú confirmas la instalación.", "Download in advance. You approve installation."),
               actions.preferences.autoDownload);
    preference("##keep-previous", tr("Conservar versión anterior", "Keep previous version"),
               tr("Copia adicional de programas y partidas en .solstice/channel-backups.",
                  "Extra program and save backup in .solstice/channel-backups."), actions.preferences.keepPrevious);
    section_heading("MODS", assets, scale);
    const ImVec2 warning = ImGui::GetCursorScreenPos();
    info_row("mod-warning", tr("Confirmar cambios de mods", "Confirm mod changes"),
             tr("Mostrar un aviso antes de desactivar o quitar un mod.", "Show a warning before disabling or removing a mod."),
             state.hideModWarning ? kMutedText : kGood, nullptr, assets, scale, width);
    const ImVec2 afterWarning = ImGui::GetCursorScreenPos();
    if (toggle_switch("##warn-mods", {warning.x + width - 58 * scale, warning.y + 18 * scale},
                      !state.hideModWarning, true, scale)) {
        actions.restoreModWarning = state.hideModWarning;
        actions.hideModWarning = !state.hideModWarning;
    }
    ImGui::SetCursorScreenPos(afterWarning);
    const std::string runtime = state.solsticeVersion.empty() ? tr("No instalado", "Not installed") : state.solsticeVersion;
    info_row("about", tr("Acerca de", "About"), "Launcher v" LAUNCHER_VERSION "  ·  Solstice " + runtime,
             kAccentHovered, nullptr, assets, scale, width);
}

void draw_campaigns(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    if (!state.gameFound) {
        actions.chooseFolder = info_row("campaign-root", tr("Carpeta del juego", "Game folder"),
            tr("Selecciona la carpeta que contiene destiny2.exe.", "Select the folder containing destiny2.exe."),
            kWarn, tr("ELEGIR", "CHOOSE"), assets, scale, width);
        return;
    }
    section_heading(tr("INICIO DE CAMPAÑA", "CAMPAIGN START"), assets, scale);
    const auto mission = [&](std::size_t index, const char* title, const char* hint) {
        const auto issue = state.campaignContent.issue(index);
        const bool known = issue == campaigns::files.size();
        std::string text = hint;
        if (!known) {
            const bool missing = state.campaignContent.status[issue] == campaigns::Status::missing;
            text = std::string(missing ? tr("Falta o está vacío: ", "Missing or empty: ")
                                       : tr("Versión diferente: ", "Different version: ")) + campaigns::files[issue].path;
        }
        info_row(title, title, text, known ? kGood : kWarn, nullptr, assets, scale, width);
    };
    mission(3, tr("Nueva Luz", "New Light"),
            tr("Archivos verificados. Crea un personaje para empezar.", "Files verified. Create a character to begin."));
    mission(4, tr("Guerra Roja  ·  Homecoming", "Red War  ·  Homecoming"),
            tr("Archivos verificados. Acepta el encargo de Amanda en la Torre.", "Files verified. Accept Amanda's quest in the Tower."));
    mission(5, tr("Guerra Roja  ·  Adieu", "Red War  ·  Adieu"),
            tr("Archivos verificados. Vuelve a órbita tras completar Homecoming.", "Files verified. Return to orbit after Homecoming."));
    section_heading(tr("GUIONES DE MISIÓN", "MISSION SCRIPTS"), assets, scale);
    if (info_row("source", "SunriseMissions  ·  f360baf",
                 tr("Versión de referencia en GitHub.", "Reference version on GitHub."),
                 kMutedText, tr("COPIAR ENLACE", "COPY LINK"), assets, scale, width)) {
        ImGui::SetClipboardText("https://github.com/stanuwu/SunriseMissions/tree/f360baf2b49f2da0840140c994d28adfa62f50f4");
    }
    const auto importHint = state.gameRunning
        ? tr("Cierra el juego para importar.", "Close the game before importing.")
        : tr("Elige la carpeta que contiene lib. Solo se añaden archivos verificados que falten.",
             "Choose the folder containing lib. Only missing, verified files are added.");
    actions.importCampaigns = info_row("import", tr("Carpeta local", "Local folder"), importHint, kMutedText,
        state.gameRunning ? nullptr : tr("IMPORTAR", "IMPORT"), assets, scale, width);
    actions.checkCampaigns = info_row("verify", tr("Verificar archivos", "Verify files"),
        state.campaignMessage.empty() ? "bin/x64/Solstice/scripts" : state.campaignMessage, kMutedText,
        tr("VERIFICAR", "VERIFY"), assets, scale, width);
}

void draw_install(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    const auto installedLabel = std::string(state.installed.nightly ? "NIGHTLY" : "STABLE")
                              + (state.installedRelease.empty() ? "" : "  ·  " + state.installedRelease);
    section_heading(installedLabel.c_str(), assets, scale);
    const bool ready = state.updatePhase == UpdatePhase::available;
    const bool changing = state.installed.nightly != state.updates.nightly;
    const auto componentRow = [&](const char* id, const char* name, const std::string& installed,
                                  const update::Component& part, update::Choice choice) {
        std::string summary = installed.empty() ? tr("No instalado", "Not installed") : installed;
        const bool available = ready && part.available;
        if (available) {
            const auto tenths = (part.bytes + 50000) / 100000;
            summary += "  >  " + part.version + "  ·  " + std::to_string(tenths / 10) + tr(",", ".")
                       + std::to_string(tenths % 10) + " MB";
        }
        if (info_row(id, name, summary, available ? kAccent : installed.empty() ? kMutedText : kGood,
                     available ? tr("ACTUALIZAR", "UPDATE") : nullptr, assets, scale, width)) {
            actions.component = choice;
            actions.update = true;
        }
    };
    const auto& latest = state.latest;
    componentRow("launcher-build", "Launcher", state.installed.launcher.empty() ? LAUNCHER_VERSION : state.installed.launcher,
                 latest.launcher, update::Choice::launcher);
    componentRow("runtime-build", "Solstice", state.solsticeVersion, latest.solstice, update::Choice::solstice);
    const std::string folder = state.gameFound ? state.gameRoot.u8string().empty() ? std::string() : std::string(reinterpret_cast<const char*>(state.gameRoot.u8string().c_str()))
                                               : std::string(tr("No encontrada", "Not found"));
    if (info_row("folder", tr("Carpeta de Destiny 2", "Destiny 2 folder"), folder, state.gameFound ? kGood : kBad, tr("CAMBIAR", "CHANGE"), assets, scale, width)) {
        actions.chooseFolder = true;
    }
    if (info_row("backups", tr("Copias de seguridad", "Backups"), tr("Cada instalación guarda lo que reemplaza en .solstice\\release-backups", "Replaced files are backed up in .solstice\\release-backups"),
                 kGood, state.gameFound ? tr("ABRIR", "OPEN") : nullptr, assets, scale, width)) {
        actions.openBackups = true;
    }
    ImGui::Dummy({0.0F, 6.0F * scale});
    section_heading(tr("ACTUALIZACIONES", "UPDATES"), assets, scale);
    std::string detail;
    ImVec4 dot = kMutedText;
    const char* button = nullptr;
    switch (state.updatePhase) {
    case UpdatePhase::idle:
        detail = tr("Sin comprobar.", "Not checked.");
        button = tr("BUSCAR", "CHECK");
        break;
    case UpdatePhase::checking:
        detail = tr("Buscando la última versión en GitHub…", "Checking GitHub for the latest release…");
        dot = kAccent;
        break;
    case UpdatePhase::upToDate:
        detail = tr("No hay actualizaciones pendientes.", "No updates available.");
        dot = kGood;
        button = tr("BUSCAR", "CHECK");
        break;
    case UpdatePhase::available:
        if (state.recommended == update::Choice::full) {
            detail = tr("Instalador completo disponible · ", "Full installer available · ") + latest.version;
            if (changing) {
                detail = state.updates.nightly
                    ? tr("Nightly experimental. Se copiarán tus partidas antes del cambio.", "Experimental Nightly. Saves will be backed up first.")
                    : tr("Se restaurarán los programas estables y se copiarán tus partidas.", "Stable programs will replace Nightly. Saves will be backed up.");
            }
            button = changing ? (state.updates.nightly ? tr("USAR NIGHTLY", "USE NIGHTLY") : tr("VOLVER A STABLE", "RETURN TO STABLE"))
                              : tr("INSTALAR TODO", "INSTALL ALL");
        } else {
            detail = tr("Selecciona el componente que quieres actualizar.", "Select the component to update.");
            button = tr("BUSCAR", "CHECK");
        }
        dot = kAccent;
        break;
    case UpdatePhase::downloading:
        detail = tr("Descargando y verificando el paquete…", "Downloading and verifying the package…");
        dot = kAccent;
        break;
    case UpdatePhase::starting:
        detail = tr("Abriendo el instalador…", "Opening the installer…");
        dot = kAccent;
        break;
    case UpdatePhase::failed:
        detail = state.updateError;
        dot = kBad;
        button = tr("REINTENTAR", "RETRY");
        break;
    }
    std::string updateTitle = state.updates.nightly ? "Nightly" : "Stable";
    if (!latest.version.empty()) {
        updateTitle += "  ·  " + latest.version;
    }
    if (ready && state.prefetched) {
        updateTitle += tr("  ·  Descarga verificada", "  ·  Download verified");
    }
    if (info_row("update", updateTitle.c_str(), detail, dot, button, assets, scale, width)) {
        if (ready && state.recommended == update::Choice::full) {
            actions.update = true;
        } else {
            actions.checkUpdates = true;
        }
    }
}

} // namespace

void interface_language_combo(float width, bool persist) {
    const char* names[] = {"Español", "English"};
    int choice = interfaceLanguage.load() == InterfaceLanguage::english ? 1 : 0;
    ImGui::SetNextItemWidth(width);
    if (!ImGui::Combo("##interface-language", &choice, names, IM_ARRAYSIZE(names))) {
        return;
    }
    const auto language = choice == 0 ? InterfaceLanguage::spanish : InterfaceLanguage::english;
    if (persist && !save_interface_language(language)) {
        ImGui::OpenPopup("##language-error");
        return;
    }
    interfaceLanguage = language;
}

int language_combo(const char* id, const std::string& token, float width) {
    const auto languages = game_languages();
    const std::size_t current = language_index(token);
    int picked = -1;
    ImGui::SetNextItemWidth(width);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 6.0F);
    if (ImGui::BeginCombo(id, languages[current].label, ImGuiComboFlags_HeightLarge)) {
        for (std::size_t index = 0; index < languages.size(); ++index) {
            const bool selected = index == current;
            if (ImGui::Selectable(languages[index].label, selected)) {
                picked = static_cast<int>(index);
            }
            if (selected) {
                ImGui::SetItemDefaultFocus();
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopStyleVar();
    return picked;
}

void set_page(int page) {
    g_tab = page == 1 ? Tab::expansions : page == 2 ? Tab::install : page == 3 ? Tab::mods : page == 4 ? Tab::settings : page == 5 ? Tab::news : page == 6 ? Tab::campaigns : Tab::play;
}

Actions draw(const Snapshot& state, const Assets& assets, float scale) {
    Actions actions{};
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->WorkPos;
    const ImVec2 size = viewport->WorkSize;
    const ImVec2 panel{origin.x + 10 * scale, origin.y + 98 * scale};
    const ImVec2 end{origin.x + size.x, origin.y + size.y};
    const ImVec2 panelSize{size.x - 20 * scale, size.y - 106 * scale};
    draw_backdrop(origin, end, scale);
    const bool animating = transition(assets, origin, size, actions);
    if (actions.close) {
        return actions;
    }
    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::Begin("Project Solstice", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse
                     | (animating ? ImGuiWindowFlags_NoInputs : ImGuiWindowFlags_None));
    ImGui::PopStyleVar();
    ImGui::PushFont(assets.body, 0.0F);
    ImDrawList* list = ImGui::GetWindowDrawList();

    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImVec4{0.69F, 0.73F, 0.79F, 1.0F});
    draw_title_bar(scale, origin, size.x, actions);
    navigation(state, assets, scale, origin, size.x, actions);
    const bool home = g_tab == Tab::play || g_tab == Tab::expansions;
    const ImVec2 edge{end.x - 10 * scale, end.y - (home ? 31 : 7) * scale};
    list->AddRectFilled(panel, edge, IM_COL32(7, 10, 19, home ? 92 : 174));
    list->AddRect(panel, edge, colour(kBorder));
    static Tab lastPage = g_tab;
    static double changedAt = -1;
    if (lastPage != g_tab && g_tab != Tab::expansions) {
        changedAt = ImGui::GetTime();
        lastPage = g_tab;
    }
    if (home) {
        draw_play(state, assets, scale, origin, size, actions);
    } else {
        const float inset = 28 * scale;
        const char* heading = g_tab == Tab::settings ? tr("Ajustes", "Settings") : g_tab == Tab::news ? tr("Noticias", "News")
                            : g_tab == Tab::campaigns ? tr("Campañas", "Campaigns")
                            : g_tab == Tab::mods ? "Mods" : tr("Versiones", "Builds");
        list->AddText(assets.strong, 28 * scale, {panel.x + inset, panel.y + 22 * scale}, colour(kText), heading);
        if (g_tab == Tab::mods) {
            ImGui::SetCursorScreenPos({end.x - inset - 320 * scale, panel.y + 16 * scale});
            ImGui::SetNextItemWidth(320 * scale);
            if (ImGui::InputTextWithHint("##mod-search", tr("Buscar por nombre, autor o ID", "Search by name, author or ID"), g_search.InputBuf,
                                         sizeof(g_search.InputBuf), ImGuiInputTextFlags_EscapeClearsAll)) {
                g_search.Build();
                g_confirmRemove.clear();
            }
        }
        ImGui::SetCursorScreenPos({panel.x + inset, panel.y + 66 * scale});
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4{0.0F, 0.0F, 0.0F, 0.0F});
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, with_alpha(kAccent, 0.55F));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 4.0F * scale);
        ImGui::BeginChild(heading, {panelSize.x - inset * 1.4F, panelSize.y - 76 * scale}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground);
        const float rowWidth = ImGui::GetContentRegionAvail().x - 14.0F * scale;
        if (g_tab == Tab::news) {
            draw_news(assets, scale, rowWidth);
        } else if (g_tab == Tab::mods) {
            draw_mods(state, assets, scale, rowWidth, actions);
        } else if (g_tab == Tab::campaigns) {
            draw_campaigns(state, assets, scale, rowWidth, actions);
        } else if (g_tab == Tab::settings) {
            draw_settings(state, assets, scale, rowWidth, actions);
        } else {
            draw_install(state, assets, scale, rowWidth, actions);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    if (home) {
        std::string versions = "Launcher v" LAUNCHER_VERSION;
        if (!state.solsticeVersion.empty()) {
            versions += "  ·  Solstice v" + state.solsticeVersion;
        }
        const auto caption = versions + "  ·  " + tr("Sin afiliación con Bungie ni Valve", "Not affiliated with Bungie or Valve");
        const char* footer = caption.c_str();
        const float fontSize = 13 * scale;
        const float w = assets.body->CalcTextSizeA(fontSize, FLT_MAX, 0, footer).x;
        list->AddText(assets.body, fontSize, {origin.x + (size.x - w) / 2, end.y - 21 * scale},
                      colour(with_alpha(kMutedText, 0.65F)), footer);
    }
    const float fade = static_cast<float>((ImGui::GetTime() - changedAt) / 0.19);
    if (fade < 1 && !assets.capture) {
        ImGui::GetForegroundDrawList()->AddRectFilled(panel, edge, IM_COL32(5, 7, 15, (1 - fade) * 210));
    }
    expansion_dialog(state, assets, scale, actions);

    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::End();
    return actions;
}

} // namespace solstice::launcher::ui
