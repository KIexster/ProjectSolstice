#include "launcher_ui.h"

#include <cmath>
#include <cstdio>
#include <string>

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

Actions draw(const Snapshot& state, const Assets& assets, float scale) {
    Actions actions{};
    const std::string release =
        state.installedRelease.empty() ? std::string("No instalado") : "Versión " + state.installedRelease;
    begin_page(release.c_str(), assets, scale);

    if (begin_card("steam", 104.0F * scale, scale)) {
        const float titleY = ImGui::GetCursorPosY();
        card_title("CUENTA DE STEAM");
        if (state.phase == CheckPhase::done || state.phase == CheckPhase::failed) {
            const float afterTitle = ImGui::GetCursorPosY();
            ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - 112.0F * scale, titleY - 4.0F * scale});
            if (ImGui::Button("Reintentar", {112.0F * scale, 0.0F})) {
                actions.retry = true;
            }
            ImGui::SetCursorPosY(afterTitle);
        }
        if (state.phase == CheckPhase::done) {
            status_mark(true, scale);
            ImGui::TextUnformatted(state.report.personaName.c_str());
            ImGui::SameLine();
            ImGui::TextDisabled("SteamID …%s", state.report.steamIdTail.c_str());
        } else if (state.phase == CheckPhase::failed) {
            status_mark(false, scale);
            ImGui::TextWrapped("%s", state.gameFound ? describe(state.failure) : "Elige primero la carpeta del juego.");
        } else {
            ImGui::TextDisabled("Comprobando con Steam…");
        }
    }
    ImGui::EndChild();
    card_gap(scale);

    if (begin_card("requirements", 128.0F * scale, scale)) {
        card_title("REQUISITOS");
        for (std::size_t index = 0; index < std::size(kRequirements); ++index) {
            const bool known = state.phase == CheckPhase::done && index < state.report.requirements.size();
            if (known) {
                status_mark(state.report.requirements.at(index), scale);
                ImGui::TextUnformatted(kRequirements[index].name);
            } else {
                ImGui::Dummy({ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()});
                ImGui::SameLine(0.0F, 8.0F * scale);
                ImGui::TextDisabled("%s", kRequirements[index].name);
            }
        }
    }
    ImGui::EndChild();
    card_gap(scale);

    if (begin_card("install", 104.0F * scale, scale)) {
        const float titleY = ImGui::GetCursorPosY();
        card_title("PROJECT SOLSTICE");
        const float afterTitle = ImGui::GetCursorPosY();
        const char* change = state.gameFound ? "Cambiar carpeta" : "Elegir carpeta";
        const float changeWidth = 150.0F * scale;
        ImGui::SetCursorPos({ImGui::GetContentRegionMax().x - changeWidth, titleY - 4.0F * scale});
        ImGui::BeginDisabled(state.phase == CheckPhase::running);
        if (ImGui::Button(change, {changeWidth, 0.0F})) {
            actions.chooseFolder = true;
        }
        ImGui::EndDisabled();
        ImGui::SetCursorPosY(afterTitle);
        status_mark(!state.installedRelease.empty(), scale);
        if (state.installedRelease.empty()) {
            ImGui::TextUnformatted("No instalado en esta carpeta");
        } else {
            ImGui::Text("Instalado: %s", state.installedRelease.c_str());
        }
        const std::u8string folder = state.gameRoot.u8string();
        ImGui::TextDisabled("%s",
                            state.gameFound ? reinterpret_cast<const char*>(folder.c_str())
                                            : "Carpeta del juego no encontrada");
    }
    ImGui::EndChild();

    // The actions sit at the foot of the column.
    const float buttonHeight = 52.0F * scale;
    ImGui::SetCursorPosY(foot_y(buttonHeight, scale));
    const std::string reason = blocked_reason(state);
    if (reason.empty()) {
        ImGui::TextDisabled("Todo listo.");
    } else {
        ImGui::TextDisabled("%s", reason.c_str());
    }
    const bool playable = Model::can_play(state);
    ImGui::BeginDisabled(!playable);
    if (gold_button("JUGAR", assets, {220.0F * scale, buttonHeight})) {
        actions.play = true;
    }
    ImGui::EndDisabled();
    if (!state.launchError.empty()) {
        error_text(state.launchError.c_str());
    }
    end_page();
    return actions;
}

} // namespace solstice::launcher::ui
