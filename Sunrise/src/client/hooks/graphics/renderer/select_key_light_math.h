#pragma once

#include <cstddef>

/**
 * Pure maths of the character-select key light turn, kept free of Direct3D so it is unit tested.
 *
 * Character select draws its warm key light as a spotlight with a shadow map. Two constant buffers carry its
 * view-projection matrix, stored with one row per input component (x, y, z, translation), so output i of a world
 * point p is p.x * m[i] + p.y * m[4 + i] + p.z * m[8 + i] + m[12 + i]:
 * - the shadow depth pass (224 bytes, vertex shader b12) holds it in world space at floats 0..15;
 * - the lighting pass (1280 bytes, pixel shader b0) holds it relative to the camera at floats 88..103, the light's
 *   direction at floats 48..50 and its camera-relative position in rows 7 and 9 (floats 28..30 and 36..38).
 * Output 3 (w) of a perspective light is the distance along the light's direction, so (m[3], m[7], m[11]) is that
 * unit direction. Nothing here depends on values copied from a capture: each buffer is recognised by its size and by
 * those structural relations, and the key light by a direction within kKeyToleranceDegrees of the scene's key light.
 */
namespace sunrise::client::hooks::graphics::renderer::select_key_light::math {

/** Bytes of the shadow depth pass buffer. */
inline constexpr std::size_t kDepthBytes = 224;
/** Bytes of the lighting pass buffer. */
inline constexpr std::size_t kLightingBytes = 1280;
/** First float of the light matrix in the lighting buffer. */
inline constexpr std::size_t kLightingMatrix = 88;
/** First float of the light direction in the lighting buffer. */
inline constexpr std::size_t kLightingDirection = 48;
/** First floats of the two camera-relative light positions in the lighting buffer. */
inline constexpr std::size_t kLightingPositions[2] = {28, 36};
/** The direction the stock key light shines in world space (z up), downwards; measured in the game, 2026-12-15. */
inline constexpr float kKeyDirection[3] = {-0.584F, -0.408F, -0.702F};
/** How far a light may point from kKeyDirection and still be the key light. The fill light is much further off. */
inline constexpr float kKeyToleranceDegrees = 20.0F;

/** A rotation about the vertical (z) axis. */
struct Yaw {
    float cosine{1.0F};
    float sine{0.0F};
};

/** @return The rotation for an angle in degrees, counterclockwise seen from above. */
[[nodiscard]] Yaw yaw(float degrees) noexcept;

/** @return True when floats 0..15 are a perspective light matrix: (m[3], m[7], m[11]) has unit length. */
[[nodiscard]] bool is_light(const float* matrix) noexcept;

/** @return True when the light matrix points within kKeyToleranceDegrees of kKeyDirection. */
[[nodiscard]] bool is_key(const float* matrix) noexcept;

/**
 * Finds the light's position: the point whose outputs 0, 1 and 3 (x, y, w) are zero.
 * @return False when the matrix is singular.
 */
[[nodiscard]] bool centre(const float* matrix, float* output) noexcept;

/**
 * Finds the camera from the same light in both buffers: the lighting matrix is the depth matrix evaluated at
 * (p + eye), so their translations differ by the linear part applied to the eye.
 * @param depth Floats 0..15 of the depth buffer, before any turn.
 * @param lighting Floats 88..103 of the lighting buffer, before any turn.
 * @return False when the two are not the same light or the system is singular.
 */
[[nodiscard]] bool eye(const float* depth, const float* lighting, float* output) noexcept;

/**
 * Turns the light of one matrix about the world's vertical axis through the origin.
 * @param eyeX Camera x for a camera-relative matrix, 0 for a world-space one.
 * @param eyeY Camera y, likewise.
 */
void turn_matrix(float* matrix, Yaw turn, float eyeX, float eyeY) noexcept;

/**
 * Turns the key light in a depth buffer.
 * @param data The buffer's 56 floats.
 * @return True when it held the key light and was turned.
 */
[[nodiscard]] bool turn_depth(float* data, Yaw turn) noexcept;

/**
 * Turns the key light in a lighting buffer.
 * @param data The buffer's 320 floats.
 * @param depth Floats 0..15 of the latest depth buffer of the key light, before its turn.
 * @return True when it held the key light and was turned.
 */
[[nodiscard]] bool turn_lighting(float* data, const float* depth, Yaw turn) noexcept;

/*
 * Character creation lights the figure with a rig of spotlights (the key light among them) aimed at it, away from the
 * world's origin, so turning them about the origin points them away from it. There the rig is turned about the
 * vertical axis through the point the key light aims at, at the camera's height.
 */

/** A vertical axis to turn lights about: its world-space x and y. */
struct Pivot {
    float x{};
    float y{};
};

/** @return True for a spotlight: a light that points along no axis (a point light's shadow faces each do). */
[[nodiscard]] bool is_spot(const float* matrix) noexcept;

/**
 * Finds the point of a light's axis at a height.
 * @param matrix A world-space light matrix (a depth buffer's).
 * @return False when the light is about level or the matrix singular.
 */
[[nodiscard]] bool aim(const float* matrix, float height, Pivot& output) noexcept;

/** Turns a world-space light matrix (a depth buffer's floats 0..15) about the vertical axis through pivot. */
void turn_depth_about(float* data, Yaw turn, Pivot pivot) noexcept;

/**
 * Turns a spotlight in a lighting buffer about the vertical axis through pivot: its matrix, its direction and the
 * position rows that hold its position.
 * @param eye The camera's world-space position.
 * @return False when the buffer holds no spotlight (is_spot(), with the direction of its matrix).
 */
[[nodiscard]] bool turn_lighting_about(float* data, Yaw turn, const float* eye, Pivot pivot) noexcept;

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light::math
