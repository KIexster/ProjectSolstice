#include "sunrise_ui_theme.h"

#include <algorithm>
#include <imgui.h>

#include "../scaling/dpi/ui_dpi_scaling.h"

namespace sunrise::core::ui::theme {
namespace {

/** 8-pixel rounding softens the main surface without wasting panel space. */
constexpr float kWindowRounding = 8.0F;
/** 6-pixel rounding keeps controls distinct from the main surface. */
constexpr float kControlRounding = 6.0F;
/** 1-pixel borders stay clear at common display scales. */
constexpr float kBorderWidth = 1.0F;
/** Controls use color contrast instead of a second inner border. */
constexpr float kNoFrameBorderWidth = 0.0F;
/** 12 by 10 padding leaves room around dense settings controls. */
constexpr ImVec2 kWindowPadding{12.0F, 10.0F};
/** 10 by 6 spacing keeps settings easy to scan. */
constexpr ImVec2 kItemSpacing{10.0F, 6.0F};
/** 7 by 4 padding gives navigation and settings controls one shared spacing. */
constexpr ImVec2 kFramePadding{7.0F, 4.0F};

/** Warm near-white text, the logo's cream, stays readable on every panel. */
constexpr ImVec4 kText{0.96F, 0.94F, 0.89F, 1.0F};
/** Muted gray-violet text marks inactive or explanatory content. */
constexpr ImVec4 kMutedText{0.56F, 0.56F, 0.64F, 1.0F};
/** Project Solstice: the title screen's midnight navy forms the main window canvas. */
constexpr ImVec4 kWindow{0.035F, 0.040F, 0.075F, 0.98F};
/** A raised navy separates child panels from the main canvas. */
constexpr ImVec4 kPanel{0.052F, 0.058F, 0.100F, 1.0F};
/** A lighter panel tone marks passive controls and scrollbars. */
constexpr ImVec4 kControl{0.090F, 0.098F, 0.160F, 1.0F};
/** The hover tone gives a restrained pointer response. */
constexpr ImVec4 kControlHovered{0.135F, 0.145F, 0.225F, 1.0F};
/** The logo's gold identifies selection and active controls (Sunrise: orange 0.95, 0.42, 0.16). */
constexpr ImVec4 kAccent{0.89F, 0.72F, 0.39F, 1.0F};
/** A lighter gold keeps hovered active controls distinct. */
constexpr ImVec4 kAccentHovered{0.96F, 0.82F, 0.52F, 1.0F};
/** A deep amber keeps text contrast on pressed controls. */
constexpr ImVec4 kAccentActive{0.60F, 0.42F, 0.15F, 1.0F};
/** A cool low-contrast edge separates panels without bright outlines. */
constexpr ImVec4 kBorder{0.17F, 0.18F, 0.27F, 1.0F};
/** Selection uses a translucent accent so selected text stays readable. */
constexpr ImVec4 kSelection{0.89F, 0.72F, 0.39F, 0.28F};
/** An unselected tab sits between the panel and a passive control. */
constexpr ImVec4 kTab{0.070F, 0.078F, 0.128F, 1.0F};
/** A selected tab reads as part of the panel below it. */
constexpr ImVec4 kTabSelected{0.115F, 0.125F, 0.195F, 1.0F};
/** A table header sits one step above the panel it is drawn on. */
constexpr ImVec4 kTableHeader{0.098F, 0.106F, 0.172F, 1.0F};
/** Alternate table rows shift just enough to follow a wide row across. */
constexpr ImVec4 kTableRowAlt{1.0F, 1.0F, 1.0F, 0.025F};
/** A zero-alpha shadow turns off the unused second window edge. */
constexpr ImVec4 kTransparent{};

} // namespace

/** Applies the Sunrise colors and a fresh DPI-scaled copy of every authored size. */
void apply() noexcept {
    const float fontSizeBase = ImGui::GetStyle().FontSizeBase;
    ImGuiStyle style{};
    ImGui::StyleColorsDark(&style);
    style.WindowPadding = kWindowPadding;
    style.FramePadding = kFramePadding;
    style.ItemSpacing = kItemSpacing;
    style.WindowRounding = kWindowRounding;
    style.ChildRounding = kControlRounding;
    style.PopupRounding = kControlRounding;
    style.FrameRounding = kControlRounding;
    style.GrabRounding = kControlRounding;
    style.ScrollbarRounding = kControlRounding;
    style.WindowBorderSize = kBorderWidth;
    style.ChildBorderSize = kBorderWidth;
    style.PopupBorderSize = kBorderWidth;
    style.FrameBorderSize = kNoFrameBorderWidth;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = kText;
    colors[ImGuiCol_TextDisabled] = kMutedText;
    colors[ImGuiCol_WindowBg] = kWindow;
    colors[ImGuiCol_ChildBg] = kPanel;
    colors[ImGuiCol_PopupBg] = kPanel;
    colors[ImGuiCol_Border] = kBorder;
    colors[ImGuiCol_BorderShadow] = kTransparent;
    colors[ImGuiCol_FrameBg] = kControl;
    colors[ImGuiCol_FrameBgHovered] = kControlHovered;
    colors[ImGuiCol_FrameBgActive] = kAccentActive;
    colors[ImGuiCol_TitleBg] = kWindow;
    colors[ImGuiCol_TitleBgActive] = kWindow;
    colors[ImGuiCol_TitleBgCollapsed] = kWindow;
    colors[ImGuiCol_ScrollbarBg] = kPanel;
    colors[ImGuiCol_ScrollbarGrab] = kControl;
    colors[ImGuiCol_ScrollbarGrabHovered] = kControlHovered;
    colors[ImGuiCol_ScrollbarGrabActive] = kAccentActive;
    colors[ImGuiCol_CheckMark] = kAccent;
    colors[ImGuiCol_SliderGrab] = kAccent;
    colors[ImGuiCol_SliderGrabActive] = kAccentHovered;
    colors[ImGuiCol_Button] = kControl;
    colors[ImGuiCol_ButtonHovered] = kControlHovered;
    colors[ImGuiCol_ButtonActive] = kAccentActive;
    colors[ImGuiCol_Header] = kSelection;
    colors[ImGuiCol_HeaderHovered] = kControlHovered;
    colors[ImGuiCol_HeaderActive] = kAccentActive;
    colors[ImGuiCol_Separator] = kBorder;
    colors[ImGuiCol_SeparatorHovered] = kAccent;
    colors[ImGuiCol_SeparatorActive] = kAccentHovered;
    colors[ImGuiCol_ResizeGrip] = kSelection;
    colors[ImGuiCol_ResizeGripHovered] = kAccent;
    colors[ImGuiCol_ResizeGripActive] = kAccentHovered;
    colors[ImGuiCol_TextSelectedBg] = kSelection;
    colors[ImGuiCol_NavCursor] = kAccent;
    // Dear ImGui defaults these to its own blue, which is the only non-Sunrise colour left on a
    // page built from tab bars and tables.
    colors[ImGuiCol_Tab] = kTab;
    colors[ImGuiCol_TabHovered] = kControlHovered;
    colors[ImGuiCol_TabSelected] = kTabSelected;
    colors[ImGuiCol_TabSelectedOverline] = kAccent;
    colors[ImGuiCol_TabDimmed] = kPanel;
    colors[ImGuiCol_TabDimmedSelected] = kControl;
    colors[ImGuiCol_TabDimmedSelectedOverline] = kBorder;
    colors[ImGuiCol_TableHeaderBg] = kTableHeader;
    colors[ImGuiCol_TableBorderStrong] = kBorder;
    colors[ImGuiCol_TableBorderLight] = kBorder;
    colors[ImGuiCol_TableRowBg] = kTransparent;
    colors[ImGuiCol_TableRowBgAlt] = kTableRowAlt;
    colors[ImGuiCol_TextLink] = kAccent;
    colors[ImGuiCol_TreeLines] = kBorder;
    colors[ImGuiCol_DragDropTarget] = kAccent;

    // Scaling a fresh default style stops repeated monitor changes from building up error.
    const float scale = scaling::dpi::current();
    style.ScaleAllSizes(scale);
    // ScaleAllSizes truncates this one to a whole number, so any factor below 1 zeroes it and the
    // cursor draws with no area. Held at 1 instead, which is the size it is authored at.
    style.MouseCursorScale = (std::max)(1.0F, style.MouseCursorScale);
    style.FontSizeBase = fontSizeBase;
    style.FontScaleMain = scale;
    ImGui::GetStyle() = style;
}

} // namespace sunrise::core::ui::theme
