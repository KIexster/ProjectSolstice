#pragma once

#include <array>
#include <string_view>

#include "definition.h"

namespace sunrise::core::settings::steam {

/**
 * Decodes the body of a JSON string (without its quotes) holding a display name in any script.
 * Raw UTF-8 bytes and `\uXXXX` escapes (with surrogate pairs) are both accepted, and the result is
 * stored as UTF-8, the encoding Steam's GetPersonaName answers in.
 * Refused: an empty name, invalid or overlong UTF-8, lone surrogates, control characters (C0, DEL
 * and C1), and names longer than kMaximumPersonaNameBytes bytes once encoded.
 * @param encoded Borrowed encoded JSON string bytes.
 * @param output Receives the name and a trailing null, only on success.
 * @return True when the whole name was accepted.
 */
[[nodiscard]] bool decode_persona_name(std::string_view encoded,
                                       std::array<char, kPersonaNameCapacity>& output) noexcept;

} // namespace sunrise::core::settings::steam
