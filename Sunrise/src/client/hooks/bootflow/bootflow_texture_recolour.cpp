#include "bootflow_texture_recolour.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <thread>
#include <vector>

#include "bc7_codec.h"

namespace sunrise::client::hooks::bootflow::recolour {
namespace {

// The generator's P['splash_gain'], P['splash_tint'], P['splash_tittle_chroma'] and P['splash_tittle_gain']; the
// arithmetic below follows its float32 numpy expressions operation for operation, so the bytes come out the same.
/** = kBootGain of the boot-screen inversion: the splash and the inverted loading screen match. */
constexpr float kGain = 0.45F;
/** = kBootTintRed/Green/Blue of the inversion: neutral, so the splash keeps Bungie's own black, grey and blue palette
 * ("su paleta de colores", 2026-12-11), at the luma of Dawn's blue tint (0.55, 0.72, 1.0). */
constexpr float kTintRed = 0.70F;
constexpr float kTintGreen = 0.70F;
constexpr float kTintBlue = 0.70F;
/** A wordmark texel is the tittle as its blue minus red (8-bit) rises between these. */
constexpr float kTittleChromaLow = 10.0F;
constexpr float kTittleChromaHigh = 50.0F;
/** The tittle keeps its stock blue at this brightness (Dawn: 0.55). */
constexpr float kTittleGain = 1.0F;
/** The wordmark in Bungie's palette on the dark splash: the black letters turn white at this brightness, the grey
 * arc stays a light grey, and white (any opaque ground) still goes dark. Lightness in, lightness out: 0 -> 1,
 * 0.5 -> 0.5, kArcLightness -> kArcOut, 1 -> 0, straight between. */
constexpr float kLetterGain = 0.92F;
constexpr float kArcLightness = 0.80F;
constexpr float kArcOut = 0.62F;
constexpr float kHalf = 0.5F;
/** Character select's dark theme (the user's reference shots, 2026-12-11, 8-bit): the reference reads 3..10 over the
 * top and the right of the screen; the light at the top left and the lift at the bottom are drawn by the overlay
 * (graphics_select_light). The marble's middle (170) comes out near 13, its edges (134) near 9 and its glow (224)
 * near 21: a floor plus a gentle power curve, so the glow stays broad and the titan's crest keeps its contrast. */
constexpr float kDimReference = 224.0F / 255.0F;
constexpr float kDimFloor = 3.0F / 255.0F;
constexpr float kDimPeak = 18.0F / 255.0F;
constexpr float kDimGamma = 2.2F;
/** The rays of the line art: white at this brightness (the reference shows them barely). */
constexpr float kFadeGain = 0.3F;
constexpr float kByteScale = 255.0F;
constexpr float kRoundingOffset = 0.5F;
constexpr std::size_t kTexelBytes = 4;
constexpr std::size_t kColourChannels = 3;
constexpr unsigned kMaxThreads = 8;
constexpr std::size_t kBlocksPerThreadMinimum = 2048;

constexpr std::array<float, kColourChannels> kTint{kTintRed * kGain, kTintGreen * kGain, kTintBlue * kGain};

/** numpy's to_u8: clip to 0..1, scale, add a half and truncate. */
[[nodiscard]] std::uint8_t to_byte(float value) noexcept {
    const float clipped = std::clamp(value, 0.0F, 1.0F);
    return static_cast<std::uint8_t>(clipped * kByteScale + kRoundingOffset);
}

/** The rule on one RGBA8 texel. */
void darken_texel(const std::uint8_t* in, std::uint8_t* out, bool wordmark) noexcept {
    std::array<float, kTexelBytes> c{};
    for (std::size_t channel = 0; channel < kTexelBytes; ++channel) {
        c[channel] = static_cast<float>(in[channel]) / kByteScale;
    }
    std::array<float, kColourChannels> dark{};
    for (std::size_t channel = 0; channel < kColourChannels; ++channel) {
        dark[channel] = (1.0F - c[channel]) * kTint[channel];
    }
    if (wordmark) {
        for (std::size_t channel = 0; channel < kColourChannels; ++channel) {
            const float v = c[channel];
            float lightness = 0.0F;
            if (v <= kHalf) {
                lightness = 1.0F - v;
            } else if (v <= kArcLightness) {
                lightness = kHalf + (kArcOut - kHalf) * (v - kHalf) / (kArcLightness - kHalf);
            } else {
                lightness = kArcOut * (1.0F - v) / (1.0F - kArcLightness);
            }
            dark[channel] = lightness * kLetterGain;
        }
        const float chroma = static_cast<float>(in[2]) - static_cast<float>(in[0]) - kTittleChromaLow;
        const float t = std::clamp(chroma / (kTittleChromaHigh - kTittleChromaLow), 0.0F, 1.0F);
        for (std::size_t channel = 0; channel < kColourChannels; ++channel) {
            const float kept = c[channel] * kTittleGain;
            dark[channel] = dark[channel] * (1.0F - t) + kept * t;
        }
    }
    for (std::size_t channel = 0; channel < kColourChannels; ++channel) {
        out[channel] = to_byte(dark[channel]);
    }
    out[3] = to_byte(c[3]);
}

void darken_texels(const std::uint8_t* in, std::uint8_t* out, std::size_t texels, bool wordmark) noexcept {
    for (std::size_t texel = 0; texel < texels; ++texel) {
        darken_texel(in + texel * kTexelBytes, out + texel * kTexelBytes, wordmark);
    }
}

/** The dim (or fade) rule on RGBA8 texels: no inversion, the alpha kept. */
void dim_texels(const std::uint8_t* in, std::uint8_t* out, std::size_t texels, bool fade, Tint tint) noexcept {
    const std::array<float, kColourChannels> gains{tint.red, tint.green, tint.blue};
    for (std::size_t texel = 0; texel < texels; ++texel) {
        const std::uint8_t* source = in + texel * kTexelBytes;
        std::uint8_t* target = out + texel * kTexelBytes;
        for (std::size_t channel = 0; channel < kColourChannels; ++channel) {
            const float c = static_cast<float>(source[channel]) / kByteScale;
            const float value =
                fade ? c * kFadeGain : kDimFloor + kDimPeak * std::pow(c / kDimReference, kDimGamma);
            target[channel] = to_byte(value * gains[channel]);
        }
        target[3] = source[3];
    }
}

/** Decodes, recolours and re-encodes the blocks first..last. */
void darken_blocks(
    const std::uint8_t* in, std::uint8_t* out, std::size_t first, std::size_t last, Rule rule, Tint tint) noexcept {
    std::array<std::uint8_t, bc7::kBlockTexelBytes> texels{};
    std::array<std::uint8_t, bc7::kBlockTexelBytes> darkened{};
    constexpr std::size_t kBlockTexels = bc7::kBlockTexelBytes / kTexelBytes;
    for (std::size_t block = first; block < last; ++block) {
        bc7::decode_block(in + block * bc7::kBlockBytes, texels.data());
        if (rule == Rule::darkenBc7) {
            darken_texels(texels.data(), darkened.data(), kBlockTexels, false);
        } else {
            dim_texels(texels.data(), darkened.data(), kBlockTexels, false, tint);
        }
        bc7::encode_block_mode6(darkened.data(), out + block * bc7::kBlockBytes);
    }
}

/** A BC7 rule over all blocks, on a few threads when there are enough of them. */
void darken_bc7(const std::uint8_t* in, std::uint8_t* out, std::size_t blocks, Rule rule, Tint tint) noexcept {
    unsigned threads = std::thread::hardware_concurrency() / 2U;
    threads = std::clamp(threads, 1U, kMaxThreads);
    while (threads > 1U && blocks / threads < kBlocksPerThreadMinimum) {
        --threads;
    }
    if (threads == 1U) {
        darken_blocks(in, out, 0, blocks, rule, tint);
        return;
    }
    const std::size_t share = blocks / threads;
    std::vector<std::thread> workers;
    try {
        workers.reserve(threads - 1U);
        for (unsigned worker = 1; worker < threads; ++worker) {
            const std::size_t first = share * worker;
            const std::size_t last = worker + 1U == threads ? blocks : share * (worker + 1U);
            workers.emplace_back(darken_blocks, in, out, first, last, rule, tint);
        }
    } catch (...) {
        // A thread that could not start: its share is done here after the others are joined.
    }
    const std::size_t started = workers.size() + 1U;
    darken_blocks(in, out, 0, share, rule, tint);
    for (std::thread& worker : workers) {
        worker.join();
    }
    if (started < threads) {
        darken_blocks(in, out, share * started, blocks, rule, tint);
    }
}

} // namespace

const char* rule_name(Rule rule) noexcept {
    switch (rule) {
    case Rule::darken:
        return "darken";
    case Rule::darkenWordmark:
        return "wordmark";
    case Rule::darkenBc7:
        return "bc7";
    case Rule::dimBc7:
        return "dim";
    case Rule::fade:
        return "fade";
    case Rule::crest:
        return "crest";
    default:
        return "unknown";
    }
}

bool apply(Rule rule, std::span<const std::byte> stock, std::span<std::byte> output, Tint tint) noexcept {
    if (stock.empty() || output.size() != stock.size()) {
        return false;
    }
    const auto* in = reinterpret_cast<const std::uint8_t*>(stock.data());
    auto* out = reinterpret_cast<std::uint8_t*>(output.data());
    switch (rule) {
    case Rule::darken:
    case Rule::darkenWordmark:
        if (stock.size() % kTexelBytes != 0) {
            return false;
        }
        darken_texels(in, out, stock.size() / kTexelBytes, rule == Rule::darkenWordmark);
        return true;
    case Rule::crest:
        if (stock.size() != kCrestBytes) {
            return false;
        }
        // Tint even transparent texels to avoid white fringes during bilinear filtering.
        // The native UI pass brightens these channels to about 40/40/41 on the dark backdrop.
        // Move coverage inside each backplate's transparent margins. All three
        // have at least 162 empty columns on the right. Walk backwards so the
        // source alpha is also safe when the input and output share storage.
        for (std::size_t pixel = kCrestTexels; pixel != 0; --pixel) {
            const std::size_t i = (pixel - 1) * kTexelBytes;
            out[i] = 29;
            out[i + 1] = 29;
            out[i + 2] = 30;
            out[i + 3] = (pixel - 1) % kCrestWidth < kCrestOffsetX ? 0 : in[i + 3 - kCrestOffsetX * kTexelBytes];
        }
        if (in != out) {
            std::copy(stock.begin() + kCrestTexels * 4, stock.end(), output.begin() + kCrestTexels * 4);
        }
        return true;
    case Rule::fade:
        if (stock.size() % kTexelBytes != 0) {
            return false;
        }
        dim_texels(in, out, stock.size() / kTexelBytes, true, tint);
        return true;
    case Rule::darkenBc7:
    case Rule::dimBc7:
        if (stock.size() % bc7::kBlockBytes != 0) {
            return false;
        }
        darken_bc7(in, out, stock.size() / bc7::kBlockBytes, rule, tint);
        return true;
    default:
        return false;
    }
}

} // namespace sunrise::client::hooks::bootflow::recolour
