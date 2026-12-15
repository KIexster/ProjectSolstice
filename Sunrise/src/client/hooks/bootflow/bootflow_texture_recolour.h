#pragma once

#include <cstddef>
#include <span>

namespace sunrise::client::hooks::bootflow::recolour {

/**
 * How a stock texture's own bytes are recoloured before the game uploads them. The rules are the title-screen
 * generator's splash_recolour: every texel becomes (1 - c) * tint * gain with its alpha kept, which turns the
 * white Bungie splash into the near-black navy of the inverted boot screens.
 */
enum class Rule : unsigned char {
    /** RGBA8 texels, every one darkened. */
    darken,
    /** RGBA8 texels of the BUNGiE wordmark: darkened, except the tittle, found by its blue-minus-red, which keeps its stock hue at a fraction of its brightness. */
    darkenWordmark,
    /** BC7 blocks: decoded, darkened, and encoded again in mode 6. */
    darkenBc7,
    /** BC7 blocks of character select's background marble: dimmed, not inverted, so its glow stays the light from
     * the top left and the screen is the near-black grey of the stock dark theme. */
    dimBc7,
    /** RGBA8 texels of character select's 824 line art (white rays): the colour scaled down, the alpha kept, so
     * the rays stay faint over the dimmed background. */
    fade,
    /** Neutral RGB on the native class backplates. Keep the original alpha for particle blending. */
    crest,
};

inline constexpr std::size_t kCrestWidth = 697U;
inline constexpr std::size_t kCrestTexels = kCrestWidth * 400U;
inline constexpr std::size_t kCrestOffsetX = 24U;
inline constexpr std::size_t kCrestBytes = kCrestTexels * 4U + 64U; // package padding

/** A colour multiplier for the rules (white leaves them as they are). */
struct Tint final {
    float red{1.0F};
    float green{1.0F};
    float blue{1.0F};
};

/** @return A short name for logs. */
[[nodiscard]] const char* rule_name(Rule rule) noexcept;

/**
 * Recolours a stock payload into a buffer of the same size.
 * @param rule Which rule applies.
 * @param stock The bytes the game decoded from its package: RGBA8 texels or BC7 blocks.
 * @param output Receives the recoloured bytes; must be the same size as the input.
 * @param tint Multiplies the result of the dim rule (white: none).
 * @return False when the sizes do not fit the rule (not a whole number of texels or blocks); nothing is written then.
 */
[[nodiscard]] bool
apply(Rule rule, std::span<const std::byte> stock, std::span<std::byte> output, Tint tint = {}) noexcept;

} // namespace sunrise::client::hooks::bootflow::recolour
