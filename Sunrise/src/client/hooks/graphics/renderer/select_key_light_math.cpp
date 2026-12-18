#include "select_key_light_math.h"

#include <cmath>

namespace sunrise::client::hooks::graphics::renderer::select_key_light::math {
namespace {

constexpr float kPi = 3.14159265358979F;
/** Rows of a light matrix that make up its x, y and w outputs. */
constexpr std::size_t kOutputs[3] = {0, 1, 3};

/** Solves a * x = b for a 3 x 3 system with Cramer's rule. @return False when it is singular. */
[[nodiscard]] bool solve(const float (&a)[3][3], const float (&b)[3], float* x) noexcept {
    const auto det = [](const float (&m)[3][3]) {
        return m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0])
               + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
    };
    const float d = det(a);
    if (!std::isfinite(d) || std::abs(d) < 1e-6F) {
        return false;
    }
    for (std::size_t column = 0; column < 3; ++column) {
        float replaced[3][3];
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t k = 0; k < 3; ++k) {
                replaced[row][k] = k == column ? b[row] : a[row][k];
            }
        }
        x[column] = det(replaced) / d;
    }
    return std::isfinite(x[0]) && std::isfinite(x[1]) && std::isfinite(x[2]);
}

/** @return True when a and b differ by at most tolerance, scaled to their size. */
[[nodiscard]] bool near(float a, float b, float tolerance) noexcept {
    return std::abs(a - b) <= tolerance * (1.0F + std::abs(a) + std::abs(b));
}

void rotate(float& x, float& y, Yaw turn) noexcept {
    const float oldX = x;
    x = turn.cosine * oldX - turn.sine * y;
    y = turn.sine * oldX + turn.cosine * y;
}

} // namespace

Yaw yaw(float degrees) noexcept {
    const float radians = degrees * kPi / 180.0F;
    return {std::cos(radians), std::sin(radians)};
}

bool is_light(const float* matrix) noexcept {
    for (std::size_t index = 0; index < 16; ++index) {
        if (!std::isfinite(matrix[index])) {
            return false;
        }
    }
    const float length =
        std::sqrt(matrix[3] * matrix[3] + matrix[7] * matrix[7] + matrix[11] * matrix[11]);
    return std::abs(length - 1.0F) < 0.01F;
}

bool is_key(const float* matrix) noexcept {
    if (!is_light(matrix)) {
        return false;
    }
    const float dot =
        matrix[3] * kKeyDirection[0] + matrix[7] * kKeyDirection[1] + matrix[11] * kKeyDirection[2];
    const float key = std::sqrt(kKeyDirection[0] * kKeyDirection[0] + kKeyDirection[1] * kKeyDirection[1]
                                + kKeyDirection[2] * kKeyDirection[2]);
    return dot / key >= std::cos(kKeyToleranceDegrees * kPi / 180.0F);
}

bool centre(const float* matrix, float* output) noexcept {
    float a[3][3];
    float b[3];
    for (std::size_t row = 0; row < 3; ++row) {
        const std::size_t i = kOutputs[row];
        a[row][0] = matrix[i];
        a[row][1] = matrix[4 + i];
        a[row][2] = matrix[8 + i];
        b[row] = -matrix[12 + i];
    }
    return solve(a, b, output);
}

bool eye(const float* depth, const float* lighting, float* output) noexcept {
    for (std::size_t index = 0; index < 12; ++index) {
        if (!near(depth[index], lighting[index], 1e-4F)) {
            return false;
        }
    }
    float a[3][3];
    float b[3];
    for (std::size_t row = 0; row < 3; ++row) {
        const std::size_t i = kOutputs[row];
        a[row][0] = depth[i];
        a[row][1] = depth[4 + i];
        a[row][2] = depth[8 + i];
        b[row] = lighting[12 + i] - depth[12 + i];
    }
    return solve(a, b, output);
}

void turn_matrix(float* matrix, Yaw turn, float eyeX, float eyeY) noexcept {
    // Rotating the coefficient pairs evaluates the matrix at the point turned back, which turns the light forwards.
    // A camera-relative matrix also moves its translation by how much the eye's own output changed.
    for (std::size_t i = 0; i < 4; ++i) {
        const float oldX = matrix[i];
        const float oldY = matrix[4 + i];
        rotate(matrix[i], matrix[4 + i], turn);
        matrix[12 + i] += eyeX * (matrix[i] - oldX) + eyeY * (matrix[4 + i] - oldY);
    }
}

bool is_spot(const float* matrix) noexcept {
    constexpr float kAxis = 0.99F;
    return is_light(matrix) && std::abs(matrix[3]) < kAxis && std::abs(matrix[7]) < kAxis
           && std::abs(matrix[11]) < kAxis;
}

bool aim(const float* matrix, float height, Pivot& output) noexcept {
    constexpr float kLevel = 0.05F;
    float light[3];
    if (!is_light(matrix) || std::abs(matrix[11]) < kLevel || !centre(matrix, light)) {
        return false;
    }
    const float along = (height - light[2]) / matrix[11];
    output = {light[0] + matrix[3] * along, light[1] + matrix[7] * along};
    return std::isfinite(output.x) && std::isfinite(output.y);
}

void turn_depth_about(float* data, Yaw turn, Pivot pivot) noexcept {
    turn_matrix(data, turn, -pivot.x, -pivot.y);
}

bool turn_lighting_about(float* data, Yaw turn, const float* eye, Pivot pivot) noexcept {
    float* matrix = data + kLightingMatrix;
    float* direction = data + kLightingDirection;
    float light[3];
    if (!is_spot(matrix) || !near(direction[0], matrix[3], 1e-4F) || !near(direction[1], matrix[7], 1e-4F)
        || !near(direction[2], matrix[11], 1e-4F) || !centre(matrix, light)) {
        return false;
    }
    // The matrix is camera-relative: turning it about the pivot is turning it about the origin with the eye moved
    // by the pivot.
    turn_matrix(matrix, turn, eye[0] - pivot.x, eye[1] - pivot.y);
    rotate(direction[0], direction[1], turn);
    float turnedX = light[0] + eye[0] - pivot.x;
    float turnedY = light[1] + eye[1] - pivot.y;
    rotate(turnedX, turnedY, turn);
    for (const std::size_t first : kLightingPositions) {
        float* position = data + first;
        if (near(position[0], light[0], 1e-3F) && near(position[1], light[1], 1e-3F)
            && near(position[2], light[2], 1e-3F)) {
            position[0] = turnedX + pivot.x - eye[0];
            position[1] = turnedY + pivot.y - eye[1];
        }
    }
    return true;
}

bool turn_depth(float* data, Yaw turn) noexcept {
    if (!is_key(data)) {
        return false;
    }
    turn_matrix(data, turn, 0.0F, 0.0F);
    return true;
}

bool turn_lighting(float* data, const float* depth, Yaw turn) noexcept {
    float* matrix = data + kLightingMatrix;
    float* direction = data + kLightingDirection;
    if (!is_key(matrix) || !near(direction[0], matrix[3], 1e-4F) || !near(direction[1], matrix[7], 1e-4F)
        || !near(direction[2], matrix[11], 1e-4F)) {
        return false;
    }
    float camera[3];
    float light[3];
    if (!eye(depth, matrix, camera) || !centre(depth, light)) {
        return false;
    }
    turn_matrix(matrix, turn, camera[0], camera[1]);
    rotate(direction[0], direction[1], turn);
    // Each position row is turned only when it really is the light's position relative to the camera.
    float turnedX = light[0];
    float turnedY = light[1];
    rotate(turnedX, turnedY, turn);
    for (const std::size_t first : kLightingPositions) {
        float* position = data + first;
        if (near(position[0] + camera[0], light[0], 1e-3F) && near(position[1] + camera[1], light[1], 1e-3F)
            && near(position[2] + camera[2], light[2], 1e-3F)) {
            position[0] = turnedX - camera[0];
            position[1] = turnedY - camera[1];
        }
    }
    return true;
}

} // namespace sunrise::client::hooks::graphics::renderer::select_key_light::math
