#pragma once

#include <atomic>

namespace solstice::launcher {

enum class InterfaceLanguage { spanish, english };

// The installer and launcher each have one UI language. Worker threads also format status messages.
inline std::atomic<InterfaceLanguage> interfaceLanguage{InterfaceLanguage::spanish};

template <typename Char>
[[nodiscard]] const Char* tr(const Char* spanish, const Char* english) noexcept {
    return interfaceLanguage.load() == InterfaceLanguage::english ? english : spanish;
}

void load_interface_language();
[[nodiscard]] bool save_interface_language(InterfaceLanguage language);

} // namespace solstice::launcher