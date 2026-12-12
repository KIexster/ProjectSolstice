#include "launcher_ui.h"

#include "game_language.h"
#include "mod_manager.h"

#include <algorithm>
#include <cctype>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace solstice::launcher::ui {
namespace {

// Sunrise's theme (Sunrise/src/core/ui/theme/sunrise_ui_theme.cpp), so the launcher matches the in-game overlay.
constexpr ImVec4 kText{0.96F, 0.94F, 0.89F, 1.0F};
constexpr ImVec4 kMutedText{0.56F, 0.56F, 0.64F, 1.0F};
constexpr ImVec4 kWindow{0.035F, 0.040F, 0.075F, 1.0F};
constexpr ImVec4 kPanel{0.052F, 0.058F, 0.100F, 1.0F};
constexpr ImVec4 kControl{0.090F, 0.098F, 0.160F, 1.0F};
constexpr ImVec4 kControlHovered{0.135F, 0.145F, 0.225F, 1.0F};
constexpr ImVec4 kAccent{0.89F, 0.72F, 0.39F, 1.0F};
constexpr ImVec4 kAccentHovered{0.96F, 0.82F, 0.52F, 1.0F};
constexpr ImVec4 kAccentActive{0.60F, 0.42F, 0.15F, 1.0F};
constexpr ImVec4 kBorder{0.17F, 0.18F, 0.27F, 1.0F};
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
        return "No se encontró Destiny 2: pulsa Elegir carpeta y selecciona la que tiene destiny2.exe.";
    }
    if (state.gameRunning) {
        return "Destiny 2 ya está abierto.";
    }
    if (state.phase == CheckPhase::running || state.phase == CheckPhase::idle) {
        return "Comprobando tu cuenta con Steam…";
    }
    if (state.phase == CheckPhase::failed) {
        return "No se pudo comprobar tu cuenta: abre Steam y pulsa Reintentar.";
    }
    if (!state.report.meets_requirements()) {
        return "Te faltan expansiones: cómpralas en Steam y pulsa Reintentar.";
    }
    if (state.installedRelease.empty()) {
        return "Project Solstice no está instalado en esta carpeta.";
    }
    if (state.simulation != Simulation::none) {
        return "Simulación de prueba: Jugar está desactivado.";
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

// The launcher page: a frameless window with its own title bar, tabs, an account menu, a hero title over an animated
// halftone field (navy with a warm gold sun), status tags and a footer bar with Play.

enum class Tab { play, expansions, install, mods };
int g_modFilter = 0; // 0 all, 1 weapons, 2 maps, 3 other
std::string g_confirmRemove;
Tab g_tab = Tab::play;

constexpr float kMargin = 16.0F;
constexpr float kTitleBar = 40.0F;
constexpr float kTabRow = 48.0F;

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

/** The moving halftone field behind everything: dots grow where the navy clouds and the gold sun are brightest. */
void draw_halftone(ImDrawList* list, ImVec2 origin, ImVec2 size, float scale, float time) {
    const float step = 6.0F * scale;
    struct Blob {
        float x, y, radius, strength;
        bool warm;
    };
    const Blob blobs[] = {
        {0.80F + 0.05F * std::sin(time * 0.11F), 0.08F + 0.06F * std::cos(time * 0.09F), 0.40F, 0.80F, false},
        {0.16F + 0.06F * std::cos(time * 0.07F), 0.98F + 0.04F * std::sin(time * 0.13F), 0.36F, 0.70F, false},
        {0.58F + 0.08F * std::sin(time * 0.05F), 0.55F + 0.05F * std::sin(time * 0.08F), 0.30F, 0.40F, false},
        {0.64F + 0.05F * std::sin(time * 0.06F), 0.38F + 0.04F * std::cos(time * 0.10F), 0.22F, 0.95F, true},
    };
    const ImVec4 cool{0.13F, 0.20F, 0.62F, 1.0F};
    const ImVec4 warm{0.89F, 0.66F, 0.30F, 1.0F};
    for (float y = origin.y + step * 0.5F; y < origin.y + size.y; y += step) {
        const float v = (y - origin.y) / size.y;
        // Every other row is offset half a cell: the classic halftone screen.
        const float shift = std::fmod((y - origin.y) / step, 2.0F) < 1.0F ? 0.0F : step * 0.5F;
        for (float x = origin.x + step * 0.5F + shift; x < origin.x + size.x; x += step) {
            const float u = (x - origin.x) / size.x;
            float coolLevel = 0.0F;
            float warmLevel = 0.0F;
            for (const Blob& blob : blobs) {
                const float dx = (u - blob.x) * 1.6F;
                const float dy = v - blob.y;
                const float level = blob.strength * std::exp(-(dx * dx + dy * dy) / (blob.radius * blob.radius));
                (blob.warm ? warmLevel : coolLevel) += level;
            }
            // A slow ripple keeps the field alive between the blobs.
            const float ripple = 0.08F * std::sin(u * 9.0F + time * 0.4F) * std::cos(v * 7.0F - time * 0.3F);
            const float level = std::clamp(coolLevel + warmLevel + ripple, 0.0F, 1.0F);
            const float half = std::sqrt(level) * step * 0.36F;
            if (level < 0.12F) {
                continue;
            }
            const float mix = std::clamp(warmLevel / std::max(coolLevel + warmLevel, 0.001F) * 2.4F - 0.7F, 0.0F, 1.0F);
            const ImVec4 tint{cool.x + (warm.x - cool.x) * mix, cool.y + (warm.y - cool.y) * mix,
                              cool.z + (warm.z - cool.z) * mix, 0.16F + 0.62F * level};
            list->AddRectFilled({x - half, y - half}, {x + half, y + half}, colour(tint));
        }
    }
}

/** A small icon drawn from lines, so no icon font is needed. */
enum class Icon { play, list, box, folder, user, minimize, close, chevron, refresh, grid };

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

/** The account menu that opens from the pill at the top right. */
void account_menu(const Snapshot& state, const Assets& assets, float scale, Actions& actions) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {14.0F * scale, 14.0F * scale});
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 8.0F * scale);
    ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 1.0F);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, with_alpha(kPanel, 0.98F));
    if (ImGui::BeginPopup("account")) {
        const bool known = state.phase == CheckPhase::done;
        const std::string name = known ? state.report.personaName : std::string("Sin comprobar");
        ImDrawList* list = ImGui::GetWindowDrawList();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        avatar(list, {at.x + 20.0F * scale, at.y + 20.0F * scale}, 20.0F * scale, name, assets);
        list->AddText(assets.strong, assets.strong->LegacySize, {at.x + 52.0F * scale, at.y + 2.0F * scale}, colour(kText), name.c_str());
        const std::string sub = known ? "SteamID …" + state.report.steamIdTail : std::string("Abre Steam y reintenta");
        list->AddText(assets.body, assets.body->LegacySize * 0.82F, {at.x + 52.0F * scale, at.y + 24.0F * scale},
                      colour(kMutedText), sub.c_str());
        ImGui::Dummy({240.0F * scale, 48.0F * scale});
        ImGui::Separator();
        std::size_t owned = 0;
        for (const bool met : state.report.requirements) {
            owned += met ? 1U : 0U;
        }
        const std::string expansions = known ? std::to_string(owned) + " de " + std::to_string(std::size(kRequirements)) + " necesarias"
                                             : std::string("Sin comprobar");
        if (ImGui::Selectable("Mis expansiones", false, 0, {0.0F, 24.0F * scale})) {
            g_tab = Tab::expansions;
        }
        ImGui::SameLine(150.0F * scale);
        ImGui::TextDisabled("%s", expansions.c_str());
        if (ImGui::Selectable("Cambiar carpeta del juego", false, 0, {0.0F, 24.0F * scale})) {
            actions.chooseFolder = true;
        }
        ImGui::BeginDisabled(state.phase == CheckPhase::running);
        if (ImGui::Selectable("Volver a comprobar con Steam", false, 0, {0.0F, 24.0F * scale})) {
            actions.retry = true;
        }
        ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void draw_title_bar(const Assets& assets, float scale, ImVec2 origin, float width, Actions& actions) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const float logo = 20.0F * scale;
    if (assets.logo != ImTextureID{}) {
        list->AddImage(ImTextureRef(assets.logo), {origin.x + kMargin * scale, origin.y + 10.0F * scale},
                       {origin.x + kMargin * scale + logo, origin.y + 10.0F * scale + logo});
    }
    const float textX = origin.x + kMargin * scale + logo + 8.0F * scale;
    list->AddText(assets.strong, assets.strong->LegacySize * 0.9F, {textX, origin.y + 11.0F * scale}, colour(kText), "Solstice");
    const float nameWidth = assets.strong->CalcTextSizeA(assets.strong->LegacySize * 0.9F, FLT_MAX, 0.0F, "Solstice").x;
    list->AddText(assets.body, assets.body->LegacySize * 0.78F, {textX + nameWidth + 8.0F * scale, origin.y + 13.5F * scale},
                  colour(kMutedText), "launcher");
    const ImVec2 button{44.0F * scale, kTitleBar * scale};
    const float closeX = origin.x + width - button.x;
    if (flat_button("##close", {closeX, origin.y}, button, false, 0.0F, {0.70F, 0.20F, 0.18F, 1.0F})) {
        actions.close = true;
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

void draw_tabs(const Snapshot& state, const Assets& assets, float scale, ImVec2 origin, float width, Actions& actions) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    struct TabInfo {
        Tab tab;
        Icon icon;
        const char* label;
        const char* id;
    };
    const TabInfo tabs[] = {{Tab::play, Icon::play, "Jugar", "##tab-play"},
                            {Tab::expansions, Icon::box, "Expansiones", "##tab-exp"},
                            {Tab::install, Icon::list, "Instalación", "##tab-install"},
                            {Tab::mods, Icon::grid, "Mods", "##tab-mods"}};
    const float height = 36.0F * scale;
    const float pad = 4.0F * scale;
    float x = origin.x + kMargin * scale + pad;
    const float y = origin.y + 4.0F * scale;
    float groupWidth = pad;
    for (const TabInfo& info : tabs) {
        groupWidth += assets.body->CalcTextSizeA(assets.body->LegacySize, FLT_MAX, 0.0F, info.label).x + 46.0F * scale + pad;
    }
    list->AddRectFilled({x - pad, y - pad}, {x - pad + groupWidth, y + height + pad}, colour(with_alpha(kPanel, 0.85F)), 8.0F * scale);
    list->AddRect({x - pad, y - pad}, {x - pad + groupWidth, y + height + pad}, colour(kBorder), 8.0F * scale, 0, 1.0F * scale);
    for (const TabInfo& info : tabs) {
        const float labelWidth = assets.body->CalcTextSizeA(assets.body->LegacySize, FLT_MAX, 0.0F, info.label).x;
        const ImVec2 size{labelWidth + 46.0F * scale, height};
        const bool selected = g_tab == info.tab;
        if (flat_button(info.id, {x, y}, size, selected, 6.0F * scale)) {
            g_tab = info.tab;
        }
        const ImU32 tint = colour(selected ? kText : kMutedText);
        draw_icon(list, info.icon, {x + 18.0F * scale, y + height * 0.5F}, 12.0F * scale, selected ? colour(kAccent) : tint, scale);
        list->AddText(assets.body, assets.body->LegacySize, {x + 32.0F * scale, y + (height - assets.body->LegacySize) * 0.5F},
                      tint, info.label);
        x += size.x + pad;
    }

    // The account pill and the folder button on the right.
    const bool known = state.phase == CheckPhase::done;
    const std::string name = known ? state.report.personaName : std::string("Steam");
    const float nameWidth = assets.body->CalcTextSizeA(assets.body->LegacySize, FLT_MAX, 0.0F, name.c_str()).x;
    const ImVec2 pill{nameWidth + 74.0F * scale, height + pad * 2.0F};
    const ImVec2 pillAt{origin.x + width - kMargin * scale - pill.x, y - pad};
    list->AddRectFilled(pillAt, {pillAt.x + pill.x, pillAt.y + pill.y}, colour(with_alpha(kPanel, 0.85F)), 8.0F * scale);
    list->AddRect(pillAt, {pillAt.x + pill.x, pillAt.y + pill.y}, colour(kBorder), 8.0F * scale, 0, 1.0F * scale);
    if (flat_button("##account", pillAt, pill, false, 8.0F * scale)) {
        ImGui::OpenPopup("account");
    }
    if (known) {
        avatar(list, {pillAt.x + 22.0F * scale, pillAt.y + pill.y * 0.5F}, 13.0F * scale, name, assets);
    } else {
        draw_icon(list, Icon::user, {pillAt.x + 22.0F * scale, pillAt.y + pill.y * 0.5F}, 16.0F * scale, colour(kMutedText), scale);
    }
    list->AddText(assets.body, assets.body->LegacySize, {pillAt.x + 42.0F * scale, pillAt.y + (pill.y - assets.body->LegacySize) * 0.5F},
                  colour(kText), name.c_str());
    draw_icon(list, Icon::chevron, {pillAt.x + pill.x - 18.0F * scale, pillAt.y + pill.y * 0.5F}, 12.0F * scale, colour(kMutedText), scale);
    ImGui::SetNextWindowPos({pillAt.x + pill.x, pillAt.y + pill.y + 6.0F * scale}, ImGuiCond_Always, {1.0F, 0.0F});
    account_menu(state, assets, scale, actions);

    const ImVec2 square{pill.y, pill.y};
    const ImVec2 folderAt{pillAt.x - square.x - 8.0F * scale, pillAt.y};
    list->AddRectFilled(folderAt, {folderAt.x + square.x, folderAt.y + square.y}, colour(with_alpha(kPanel, 0.85F)), 8.0F * scale);
    list->AddRect(folderAt, {folderAt.x + square.x, folderAt.y + square.y}, colour(kBorder), 8.0F * scale, 0, 1.0F * scale);
    if (flat_button("##folder", folderAt, square, false, 8.0F * scale)) {
        actions.chooseFolder = true;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Cambiar la carpeta del juego");
    }
    draw_icon(list, Icon::folder, {folderAt.x + square.x * 0.5F, folderAt.y + square.y * 0.5F}, 16.0F * scale, colour(kMutedText), scale);
}

void draw_play(const Snapshot& state, const Assets& assets, float scale, ImVec2 at, ImVec2 size, Actions& actions) {
    ImDrawList* list = ImGui::GetWindowDrawList();
    const bool known = state.phase == CheckPhase::done;
    if (known) {
        const char* welcome = "Bienvenido de nuevo,";
        const float smallSize = assets.body->LegacySize * 0.86F;
        const float welcomeWidth = assets.body->CalcTextSizeA(smallSize, FLT_MAX, 0.0F, welcome).x;
        list->AddText(assets.body, smallSize, {at.x + size.x - 24.0F * scale - welcomeWidth, at.y + 20.0F * scale}, colour(kMutedText), welcome);
        const float nameWidth = assets.strong->CalcTextSizeA(assets.strong->LegacySize, FLT_MAX, 0.0F, state.report.personaName.c_str()).x;
        list->AddText(assets.strong, assets.strong->LegacySize, {at.x + size.x - 24.0F * scale - nameWidth, at.y + 40.0F * scale},
                      colour(kText), state.report.personaName.c_str());
    }

    // The hero: a gold caption, the wide light title with a thin sun line, and the status tags.
    const float left = at.x + 32.0F * scale;
    const float captionY = at.y + 96.0F * scale;
    tracked_text(list, assets.caption, assets.caption->LegacySize, {left + 2.0F * scale, captionY}, colour(kAccent),
                 "PROJECT  ·  DESTINY 2  ·  BUILD 86657", 2.2F * scale);
    const float titleSize = assets.display->LegacySize;
    const float titleY = captionY + 18.0F * scale;
    tracked_text(list, assets.display, titleSize, {left - 4.0F * scale, titleY}, colour(kText), "SOLSTICE", 22.0F * scale);
    const float titleWidth = tracked_width(assets.display, titleSize, "SOLSTICE", 22.0F * scale);
    const float lineY = titleY + titleSize * 1.02F;
    list->AddRectFilledMultiColor({left, lineY}, {left + titleWidth * 0.55F, lineY + 2.0F * scale}, colour(kAccent),
                                  colour(with_alpha(kAccent, 0.0F)), colour(with_alpha(kAccent, 0.0F)), colour(kAccent));

    float x = left;
    const float tagY = lineY + 22.0F * scale;
    const float gap = 8.0F * scale;
    if (state.phase == CheckPhase::done) {
        x += tag(list, {x, tagY}, ("Steam: " + state.report.personaName).c_str(), kGood, assets, scale) + gap;
        const bool met = state.report.meets_requirements();
        x += tag(list, {x, tagY}, met ? "Forsaken y Shadowkeep" : "Faltan expansiones", met ? kGood : kBad, assets, scale) + gap;
    } else if (state.phase == CheckPhase::failed) {
        x += tag(list, {x, tagY}, "Steam sin comprobar", kBad, assets, scale) + gap;
    } else {
        x += tag(list, {x, tagY}, "Comprobando con Steam…", kAccent, assets, scale) + gap;
    }
    const std::string release = state.installedRelease.empty() ? std::string("Solstice no instalado") : "Solstice " + state.installedRelease;
    x += tag(list, {x, tagY}, release.c_str(), state.installedRelease.empty() ? kWarn : kGood, assets, scale) + gap;
    if (state.updatePhase == UpdatePhase::available) {
        const std::string text = "Actualización " + state.latestRelease + " disponible";
        const ImVec2 tagAt{x, tagY};
        const float tagWidth = tag(list, tagAt, text.c_str(), kAccent, assets, scale);
        ImGui::SetCursorScreenPos(tagAt);
        if (ImGui::InvisibleButton("##update-tag", {tagWidth, 28.0F * scale})) {
            g_tab = Tab::install;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        x += tagWidth + gap;
    }
    if (state.gameRunning) {
        tag(list, {x, tagY}, "Destiny 2 abierto", kWarn, assets, scale);
    } else if (!state.gameFound) {
        tag(list, {x, tagY}, "Juego no encontrado", kBad, assets, scale);
    }

    // The footer bar: status, progress and Play.
    const float barHeight = 92.0F * scale;
    const ImVec2 bar{at.x + 16.0F * scale, at.y + size.y - barHeight - 16.0F * scale};
    const ImVec2 barEnd{at.x + size.x - 16.0F * scale, bar.y + barHeight};
    list->AddRectFilled(bar, barEnd, colour(with_alpha(kWindow, 0.88F)), 6.0F * scale);
    list->AddRect(bar, barEnd, colour(kBorder), 6.0F * scale, 0, 1.0F * scale);
    const std::string reason = blocked_reason(state);
    const bool playable = Model::can_play(state);
    const char* heading = playable ? "Listo para jugar"
                          : state.phase == CheckPhase::running || state.phase == CheckPhase::idle ? "Comprobando"
                                                                                                   : "No disponible";
    list->AddText(assets.strong, assets.strong->LegacySize, {bar.x + 20.0F * scale, bar.y + 16.0F * scale}, colour(kText), heading);
    const std::string detail = !state.launchError.empty() ? state.launchError
                               : playable ? "Project Solstice " + state.installedRelease + " en " + state.gameRoot.filename().string()
                                          : reason;
    list->AddText(assets.body, assets.body->LegacySize * 0.86F, {bar.x + 20.0F * scale, bar.y + 40.0F * scale},
                  colour(state.launchError.empty() ? kMutedText : kBad), detail.c_str());
    const ImVec2 button{170.0F * scale, 50.0F * scale};
    const ImVec2 buttonAt{barEnd.x - 20.0F * scale - button.x, bar.y + (barHeight - button.y) * 0.5F};
    const float comboWidth = 190.0F * scale;
    const float comboX = buttonAt.x - 16.0F * scale - comboWidth;
    list->AddText(assets.body, assets.body->LegacySize * 0.78F, {comboX, bar.y + 14.0F * scale}, colour(kMutedText),
                  "Idioma del juego");
    ImGui::SetCursorScreenPos({comboX, bar.y + 36.0F * scale});
    ImGui::BeginDisabled(state.gameRunning || !state.gameFound);
    if (const int picked = language_combo("##language-play", state.language, comboWidth); picked >= 0) {
        actions.language = picked;
    }
    ImGui::EndDisabled();
    const float trackEnd = comboX - 28.0F * scale;
    const float trackY = bar.y + 68.0F * scale;
    list->AddRectFilled({bar.x + 20.0F * scale, trackY}, {trackEnd, trackY + 3.0F * scale}, colour(kControl), 2.0F * scale);
    const float trackWidth = trackEnd - bar.x - 20.0F * scale;
    if (state.phase == CheckPhase::running || state.phase == CheckPhase::idle) {
        const float t = std::fmod(static_cast<float>(ImGui::GetTime()) * 0.6F, 1.0F);
        const float start = bar.x + 20.0F * scale + trackWidth * std::max(0.0F, t * 1.3F - 0.3F);
        const float end = bar.x + 20.0F * scale + trackWidth * std::min(1.0F, t * 1.3F);
        list->AddRectFilled({start, trackY}, {end, trackY + 3.0F * scale}, colour(kAccent), 2.0F * scale);
    } else {
        // How many of the four conditions hold: Steam, expansions, installed, game closed.
        int ready = 0;
        ready += state.phase == CheckPhase::done ? 1 : 0;
        ready += state.phase == CheckPhase::done && state.report.meets_requirements() ? 1 : 0;
        ready += state.installedRelease.empty() ? 0 : 1;
        ready += state.gameFound && !state.gameRunning ? 1 : 0;
        const float fill = trackWidth * static_cast<float>(ready) / 4.0F;
        list->AddRectFilled({bar.x + 20.0F * scale, trackY}, {bar.x + 20.0F * scale + fill, trackY + 3.0F * scale},
                            colour(playable ? kAccent : kWarn), 2.0F * scale);
    }
    ImGui::SetCursorScreenPos(buttonAt);
    ImGui::BeginDisabled(!playable);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0F * scale);
    if (gold_button("##play", assets, button)) {
        actions.play = true;
    }
    ImGui::PopStyleVar();
    ImGui::EndDisabled();
    const ImU32 ink = colour(playable ? kInkOnGold : with_alpha(kInkOnGold, 0.6F));
    const float labelWidth = tracked_width(assets.button, assets.button->LegacySize, "JUGAR", 2.0F * scale);
    const float groupWidth = 22.0F * scale + labelWidth;
    const float startX = buttonAt.x + (button.x - groupWidth) * 0.5F;
    draw_icon(list, Icon::play, {startX + 5.0F * scale, buttonAt.y + button.y * 0.5F}, 12.0F * scale, ink, scale);
    tracked_text(list, assets.button, assets.button->LegacySize,
                 {startX + 22.0F * scale, buttonAt.y + (button.y - assets.button->LegacySize) * 0.5F}, ink, "JUGAR", 2.0F * scale);
}

void section_heading(const char* text, const Assets& assets, float scale) {
    const ImVec2 at = ImGui::GetCursorScreenPos();
    tracked_text(ImGui::GetWindowDrawList(), assets.caption, assets.caption->LegacySize, at, colour(kMutedText), text, 1.6F * scale);
    ImGui::Dummy({0.0F, assets.caption->LegacySize + 10.0F * scale});
}

void draw_expansions(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    const bool known = state.phase == CheckPhase::done;
    section_heading("CUENTA DE STEAM", assets, scale);
    const std::string account = known ? state.report.personaName + "  ·  SteamID …" + state.report.steamIdTail
                                : state.phase == CheckPhase::failed ? std::string(describe(state.failure))
                                                                    : std::string("Comprobando con Steam…");
    if (info_row("account", known ? "Sesión iniciada en Steam" : "Sin comprobar", account,
                 known ? kGood : state.phase == CheckPhase::failed ? kBad : kAccent,
                 state.phase == CheckPhase::running ? nullptr : "REINTENTAR", assets, scale, width)) {
        actions.retry = true;
    }
    ImGui::Dummy({0.0F, 6.0F * scale});
    section_heading("NECESARIAS PARA JUGAR", assets, scale);
    for (std::size_t index = 0; index < std::size(kRequirements); ++index) {
        const bool met = known && index < state.report.requirements.size() && state.report.requirements.at(index);
        info_row(kRequirements[index].name, kRequirements[index].name,
                 !known ? std::string("Sin comprobar") : met ? std::string("En tu biblioteca") : std::string("No la tienes: cómprala en Steam y reintenta"),
                 !known ? kMutedText : met ? kGood : kBad, nullptr, assets, scale, width);
    }
    if (known && !state.report.dlc.empty()) {
        ImGui::Dummy({0.0F, 6.0F * scale});
        section_heading("OTRO CONTENIDO DE TU CUENTA", assets, scale);
        std::vector<DlcEntry> entries = state.report.dlc;
        std::stable_sort(entries.begin(), entries.end(), [](const DlcEntry& a, const DlcEntry& b) { return a.owned && !b.owned; });
        for (const DlcEntry& entry : entries) {
            const ImVec2 at = ImGui::GetCursorScreenPos();
            ImDrawList* list = ImGui::GetWindowDrawList();
            list->AddCircleFilled({at.x + 18.0F * scale, at.y + 10.0F * scale}, 3.0F * scale, colour(entry.owned ? kGood : kMutedText));
            list->AddText(assets.body, assets.body->LegacySize * 0.9F, {at.x + 32.0F * scale, at.y}, colour(kText), entry.name.c_str());
            const char* owned = entry.owned ? "En tu biblioteca" : "No la tienes";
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
    const char* names[] = {"Todos", "Armas", "Mapas", "Otros"};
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
        }
        ImGui::PopID();
        list->AddRect({x, at.y}, {x + size.x, at.y + size.y}, colour(selected ? kAccent : kBorder), size.y * 0.5F, 0, 1.0F * scale);
        list->AddText(assets.body, assets.body->LegacySize * 0.9F, {x + 12.0F * scale, at.y + 6.0F * scale},
                      colour(selected ? kText : kMutedText), label.c_str());
        x += size.x + 6.0F * scale;
    }
    float right = at.x + width;
    for (const auto& [label, flag] : {std::pair{"CARPETA", &actions.openMods}, std::pair{"DESDE CARPETA", &actions.modInstallFolder},
                                      std::pair{"INSTALAR ZIP", &actions.modInstallZip}}) {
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
        notice = "Destiny 2 está abierto: los mods se pueden ver pero no cambiar hasta cerrarlo.";
        noticeError = true;
    } else if (notice.empty()) {
        notice = "Los cambios se aplican la próxima vez que abras el juego. Nada se borra: lo desactivado y lo quitado se guarda.";
    }
    ImGui::PushStyleColor(ImGuiCol_Text, noticeError ? kBad : kMutedText);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + width);
    ImGui::TextWrapped("%s", notice.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::Dummy({0.0F, 4.0F * scale});

    if (!state.gameFound) {
        ImGui::TextDisabled("Elige primero la carpeta del juego.");
        return;
    }
    bool any = false;
    for (const mods::Mod& mod : state.mods) {
        const int group = mod.category == mods::Category::weapon ? 1 : mod.category == mods::Category::map ? 2 : 3;
        if (g_modFilter != 0 && g_modFilter != group) {
            continue;
        }
        any = true;
        const ImVec2 row = ImGui::GetCursorScreenPos();
        const float height = 66.0F * scale;
        list->AddRectFilled(row, {row.x + width, row.y + height}, colour(with_alpha(kWindow, 0.75F)), 4.0F * scale);
        list->AddRect(row, {row.x + width, row.y + height}, colour(mod.enabled ? with_alpha(kAccent, 0.45F) : kBorder), 4.0F * scale, 0,
                      1.0F * scale);
        list->AddCircleFilled({row.x + 18.0F * scale, row.y + 22.0F * scale}, 3.5F * scale, colour(mod.enabled ? kGood : kMutedText));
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
        std::string detail = mod.familyMain                           ? std::string("Generado por Sundial  ·  ")
                             : !mod.family.empty()                     ? std::string("Hecho con Sundial, va con Parhelion  ·  ")
                             : mod.authors.empty()                     ? std::string()
                                                                       : "por " + mod.authors + "  ·  ";
        detail += size_text(mod.bytes);
        if (!mod.dependencies.empty()) {
            detail += mod.familyMain ? "  ·  incluye: " : "  ·  necesita: ";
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
            detail = "mod.json ilegible: Sunrise no lo cargará.";
        } else if (mod.enabled && !missing.empty()) {
            detail = "Sunrise no lo cargará: falta activar " + missing + ".";
        }
        list->PushClipRect(row, {row.x + width - 170.0F * scale, row.y + height}, true);
        list->AddText(assets.body, assets.body->LegacySize * 0.84F, {row.x + 32.0F * scale, row.y + 38.0F * scale},
                      colour(broken ? kBad : kMutedText), detail.c_str());
        list->PopClipRect();

        ImGui::PushID(mod.id.c_str());
        const char* stateLabel = mod.enabled ? "Activado" : "Desactivado";
        const float stateWidth = assets.body->CalcTextSizeA(assets.body->LegacySize * 0.82F, FLT_MAX, 0.0F, stateLabel).x;
        const float switchX = row.x + width - 52.0F * scale - 40.0F * scale - 10.0F * scale;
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
            ImGui::SetTooltip("Hecho con Sundial: se activa, desactiva y quita junto con Parhelion.");
        }
        // Keep the two-click safeguard when the inventory warning is hidden.
        const bool armed = g_confirmRemove == mod.id;
        ImGui::SetCursorScreenPos({row.x + width - 52.0F * scale, row.y + 8.0F * scale});
        ImGui::BeginDisabled(locked || member);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {6.0F * scale, 4.0F * scale});
        if (armed) {
            ImGui::PushStyleColor(ImGuiCol_Button, with_alpha(kBad, 0.85F));
        }
        if (ImGui::Button(armed ? "¿Sí?" : "Quitar", {44.0F * scale, 0.0F})) {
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
            ImGui::SetTooltip(member ? "Se quita junto con Parhelion." : armed ? "Pulsa otra vez para quitarlo (se guarda en mods\\.removed)." : mod.familyMain ? "Quitar Parhelion y todo lo hecho con Sundial (no se borra)." : "Quitar este mod (no se borra).");
        }
        ImGui::PopID();
        ImGui::SetCursorScreenPos({row.x, row.y + height + 8.0F * scale});
        ImGui::Dummy({width, 0.0F});
    }
    constexpr const char* title = "Confirmar cambio de mod";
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
            ImGui::TextWrapped("¿%s %s?", removing ? "Quitar" : "Desactivar", target->name.c_str());
            ImGui::Spacing();
            ImGui::TextWrapped("Si tienes equipadas o en el inventario armas u objetos de este mod, "
                               "desequípalos o bórralos antes, o el juego fallará con el error chicken al entrar.");
            ImGui::Checkbox("No volver a mostrar", &hideWarning);
            if (ImGui::Button("Cancelar") || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
                ImGui::CloseCurrentPopup();
            }
            ImGui::SameLine();
            ImGui::BeginDisabled(locked);
            if (ImGui::Button(removing ? "Quitar" : "Desactivar")) {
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
        ImGui::TextDisabled(state.mods.empty() ? "No hay mods instalados. Pulsa INSTALAR ZIP para añadir uno."
                                               : "No hay mods en esta categoría.");
    }
}

void draw_install(const Snapshot& state, const Assets& assets, float scale, float width, Actions& actions) {
    section_heading("PROJECT SOLSTICE", assets, scale);
    info_row("release", "Versión instalada",
             state.installedRelease.empty() ? std::string("No instalado en esta carpeta: ejecuta ProjectSolstice-Setup")
                                            : "Project Solstice " + state.installedRelease,
             state.installedRelease.empty() ? kWarn : kGood, nullptr, assets, scale, width);
    const std::string folder = state.gameFound ? state.gameRoot.u8string().empty() ? std::string() : std::string(reinterpret_cast<const char*>(state.gameRoot.u8string().c_str()))
                                               : std::string("No encontrada");
    if (info_row("folder", "Carpeta de Destiny 2", folder, state.gameFound ? kGood : kBad, "CAMBIAR", assets, scale, width)) {
        actions.chooseFolder = true;
    }
    if (info_row("backups", "Copias de seguridad", "Cada instalación guarda lo que reemplaza en .solstice\\release-backups",
                 kGood, state.gameFound ? "ABRIR" : nullptr, assets, scale, width)) {
        actions.openBackups = true;
    }
    {
        const ImVec2 at = ImGui::GetCursorScreenPos();
        info_row("language", "Idioma del juego",
                 state.languageError.empty() ? std::string("Se guarda en bin\\x64\\Sunrise\\settings.json y se usa al jugar")
                                             : state.languageError,
                 state.languageError.empty() ? kGood : kBad, nullptr, assets, scale, width);
        const ImVec2 after = ImGui::GetCursorScreenPos();
        const float comboWidth = 210.0F * scale;
        ImGui::SetCursorScreenPos({at.x + width - comboWidth - 12.0F * scale, at.y + 13.0F * scale});
        ImGui::BeginDisabled(state.gameRunning || !state.gameFound);
        if (const int picked = language_combo("##language-install", state.language, comboWidth); picked >= 0) {
            actions.language = picked;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorScreenPos(after);
    }
    ImGui::Dummy({0.0F, 6.0F * scale});
    section_heading("ACTUALIZACIONES", assets, scale);
    std::string detail;
    ImVec4 dot = kMutedText;
    const char* button = nullptr;
    switch (state.updatePhase) {
    case UpdatePhase::idle:
        detail = "Sin comprobar.";
        button = "BUSCAR";
        break;
    case UpdatePhase::checking:
        detail = "Buscando la última versión en GitHub…";
        dot = kAccent;
        break;
    case UpdatePhase::upToDate:
        detail = "Tienes la última versión publicada (" + state.latestRelease + ").";
        dot = kGood;
        button = "BUSCAR";
        break;
    case UpdatePhase::available:
        detail = "Versión nueva: " + state.latestRelease + ". Se descarga, se verifica y se instala con copia de seguridad.";
        dot = kAccent;
        button = "ACTUALIZAR";
        break;
    case UpdatePhase::downloading:
        detail = "Descargando y comprobando la versión " + state.latestRelease + "…";
        dot = kAccent;
        break;
    case UpdatePhase::starting:
        detail = "Abriendo el instalador…";
        dot = kAccent;
        break;
    case UpdatePhase::failed:
        detail = state.updateError;
        dot = kBad;
        button = state.latestRelease.empty() ? "BUSCAR" : "REINTENTAR";
        break;
    }
    if (info_row("update", "Project Solstice", detail, dot, button, assets, scale, width)) {
        if (state.updatePhase == UpdatePhase::available || (state.updatePhase == UpdatePhase::failed && !state.latestRelease.empty())) {
            actions.update = true;
        } else {
            actions.checkUpdates = true;
        }
    }
}

} // namespace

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
    g_tab = page == 1 ? Tab::expansions : page == 2 ? Tab::install : page == 3 ? Tab::mods : Tab::play;
}

Actions draw(const Snapshot& state, const Assets& assets, float scale) {
    Actions actions{};
    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin = viewport->WorkPos;
    const ImVec2 size = viewport->WorkSize;
    draw_halftone(ImGui::GetBackgroundDrawList(), origin, size, scale, static_cast<float>(ImGui::GetTime()));

    ImGui::SetNextWindowPos(origin);
    ImGui::SetNextWindowSize(size);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {0.0F, 0.0F});
    ImGui::Begin("Project Solstice", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings
                     | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    ImGui::PushFont(assets.body, 0.0F);
    ImDrawList* list = ImGui::GetWindowDrawList();

    draw_title_bar(assets, scale, origin, size.x, actions);
    draw_tabs(state, assets, scale, {origin.x, origin.y + kTitleBar * scale}, size.x, actions);

    // The content panel: translucent, so the halftone shows faintly through it.
    const ImVec2 panel{origin.x + kMargin * scale, origin.y + (kTitleBar + kTabRow + 8.0F) * scale};
    const ImVec2 panelEnd{origin.x + size.x - kMargin * scale, origin.y + size.y - 34.0F * scale};
    list->AddRectFilled(panel, panelEnd, colour(with_alpha(kPanel, 0.62F)), 8.0F * scale);
    list->AddRect(panel, panelEnd, colour(kBorder), 8.0F * scale, 0, 1.0F * scale);
    const ImVec2 panelSize{panelEnd.x - panel.x, panelEnd.y - panel.y};
    if (g_tab == Tab::play) {
        // The sun of the brand: a soft gold glow over the panel, behind the title, drifting with the gold dots.
        const float time = static_cast<float>(ImGui::GetTime());
        const ImVec2 sun{origin.x + size.x * (0.64F + 0.05F * std::sin(time * 0.06F)),
                         origin.y + size.y * (0.38F + 0.04F * std::cos(time * 0.10F))};
        constexpr int kSegments = 72;
        const float radius = 260.0F * scale;
        const ImVec2 white = ImGui::GetFontTexUvWhitePixel();
        list->PushClipRect(panel, panelEnd, true);
        list->PrimReserve(kSegments * 3, kSegments + 2);
        const auto hub = static_cast<ImDrawIdx>(list->_VtxCurrentIdx);
        list->PrimWriteVtx(sun, white, colour({0.89F, 0.66F, 0.30F, 0.16F}));
        for (int segment = 0; segment <= kSegments; ++segment) {
            const float angle = 6.28318530718F * static_cast<float>(segment) / static_cast<float>(kSegments);
            list->PrimWriteVtx({sun.x + std::cos(angle) * radius * 1.3F, sun.y + std::sin(angle) * radius}, white,
                               colour({0.89F, 0.66F, 0.30F, 0.0F}));
        }
        for (int segment = 0; segment < kSegments; ++segment) {
            list->PrimWriteIdx(hub);
            list->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 1 + segment));
            list->PrimWriteIdx(static_cast<ImDrawIdx>(hub + 2 + segment));
        }
        list->PopClipRect();
    }
    if (g_tab == Tab::play) {
        draw_play(state, assets, scale, panel, panelSize, actions);
    } else {
        const float inset = 28.0F * scale;
        ImGui::SetCursorScreenPos({panel.x + inset, panel.y + 22.0F * scale});
        ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImVec4{0.0F, 0.0F, 0.0F, 0.0F});
        ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, with_alpha(kAccent, 0.55F));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 4.0F * scale);
        ImGui::BeginChild("page", {panelSize.x - inset * 1.4F, panelSize.y - 36.0F * scale}, ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground);
        const float rowWidth = ImGui::GetContentRegionAvail().x - 14.0F * scale;
        if (g_tab == Tab::expansions) {
            draw_expansions(state, assets, scale, rowWidth, actions);
        } else if (g_tab == Tab::mods) {
            draw_mods(state, assets, scale, rowWidth, actions);
        } else {
            draw_install(state, assets, scale, rowWidth, actions);
        }
        ImGui::EndChild();
        ImGui::PopStyleVar();
        ImGui::PopStyleColor(2);
    }

    const char* footer = "Project Solstice  ·  no afiliado con Bungie ni con Valve";
    const float footerSize = assets.body->LegacySize * 0.78F;
    const float footerWidth = assets.body->CalcTextSizeA(footerSize, FLT_MAX, 0.0F, footer).x;
    list->AddText(assets.body, footerSize, {origin.x + (size.x - footerWidth) * 0.5F, origin.y + size.y - 24.0F * scale},
                  colour(kMutedText), footer);

    ImGui::PopFont();
    ImGui::End();
    return actions;
}

} // namespace solstice::launcher::ui
