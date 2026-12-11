#include "../../../solstice/runtime/solstice_runtime.h"
#include "client_ui_module_runtime.h"

#include <string_view>

#include "../../../core/ui/modules/registry/ui_module_registry.h"
#include "../../../core/ui/modules/ui_module_descriptor.h"
#include "../camera/camera_panel.h"
#include "../mission_launch/mission_launch_panel.h"
#include "../movement/movement_panel.h"
#include "../player/player_panel.h"

namespace sunrise::client::ui::runtime {
namespace {

/** Namespaced stable IDs prevent Client modules from colliding with Server modules. */
constexpr std::string_view kMovementStableId = "client.movement";
constexpr std::string_view kPlayerStableId = "client.player";
/** Short menu label for the shared teleport and noclip page. */
constexpr std::string_view kMovementDisplayName = "Movement";
/** Short menu label for the player page. */
constexpr std::string_view kPlayerDisplayName = "Player";

core::ui::modules::registry::PageRegistration g_movementPage;
core::ui::modules::registry::PageRegistration g_playerPage;
core::ui::modules::registry::PageRegistration g_activityLauncherPage;
/** Project Rising: Dawn's third-person camera page. */
core::ui::modules::registry::PageRegistration g_cameraPage;

} // namespace

/** @return True when the Client modules own their Core UI registry slots. */
bool initialize() noexcept {
    // Registered after movement, which is the order the menu lists them in.
    const bool movementOwned = g_movementPage.acquire(
        core::ui::modules::Owner::client, kMovementStableId, kMovementDisplayName, &movement::draw);
    const bool playerOwned = g_playerPage.acquire(
        core::ui::modules::Owner::client, kPlayerStableId, kPlayerDisplayName, &player::draw);
    const bool launcherOwned = g_activityLauncherPage.acquire(core::ui::modules::Owner::client,
                                                              "client.mission_launch",
                                                              "Activity Launcher",
                                                              &mission_launch::draw);
    // Solstice: the camera page exists only with the `thirdPersonCamera` flag.
    const bool cameraOwned =
        !solstice::runtime::features().thirdPersonCamera
        || g_cameraPage.acquire(
            core::ui::modules::Owner::client, "client.camera", "Camera", &camera::draw);
    return movementOwned && playerOwned && launcherOwned && cameraOwned;
}

/** Removes the Client modules from the Core UI registry. */
void shutdown() noexcept {
    g_cameraPage.release();
    g_activityLauncherPage.release();
    g_playerPage.release();
    g_movementPage.release();
}

} // namespace sunrise::client::ui::runtime
