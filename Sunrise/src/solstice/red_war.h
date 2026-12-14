#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string_view>

namespace solstice::red_war {

inline constexpr std::uint32_t kQuest = 0x37DD26F0U;

struct Mission {
    std::uint32_t hash;
    std::string_view package;
};

// SunriseMissions RED_WAR.md, f360baf. Exclude the scenario-less Homecoming display row.
inline constexpr std::array<Mission, 16> kRoute{{
    {0x62D85FB3U, "mission_towerfall"}, // Homecoming
    {0xB913ED3FU, "mission_journey"}, // Adieu
    {0xC83D621AU, "mission_rise"}, // Spark
    {0x7A5372B5U, "mission_deadzone"}, // Combustion
    {0xC306CC98U, "mission_vacancy"}, // Hope
    {0xBB9E35A6U, "mission_lights"}, // Riptide
    {0x988F1948U, "mission_reclamation"}, // Utopia
    {0x58DC8B41U, "mission_prospect"}, // Looped
    {0x9D857512U, "mission_calculon"}, // Six
    {0x7DFCAFFCU, "mission_leech"}, // Sacrilege
    {0x88F32E08U, "mission_heist"}, // Fury
    {0xAE72EF09U, "mission_thunder"}, // Payback
    {0x37F09185U, "mission_revenge"}, // Unbroken
    {0x4A1CA2E6U, "mission_voyage"}, // Larceny
    {0x38F926B2U, "mission_ember"}, // 1AU
    {0x20FE51B3U, "mission_reunion"}, // Chosen
}};

struct Progress {
    unsigned next{};
    std::uint64_t session{};
    std::uint64_t revision{};

    [[nodiscard]] constexpr bool matches(std::uint32_t hash, std::string_view package) const noexcept {
        return next < kRoute.size() && kRoute[next].hash == hash && kRoute[next].package == package;
    }

    [[nodiscard]] bool complete(std::uint64_t id, std::uint64_t generation) noexcept {
        if (!id || !generation || id != session || generation != revision || next >= kRoute.size()) {
            return false;
        }
        ++next;
        session = revision = 0;
        return true;
    }
};

// The State writer publishes only confirmed completions. The game thread owns progress and disk I/O.
struct Completion {
    std::uint64_t session{};
    std::uint64_t revision{};
};

// Several completions can be confirmed between two game-thread polls, so each one is queued in
// order instead of replacing the previous one. When full, the oldest entry is dropped.
class CompletionQueue {
public:
    static constexpr std::size_t kCapacity = 16;

    void store(Completion completion) noexcept {
        const std::scoped_lock lock(m_lock);
        m_items[m_end % kCapacity] = completion;
        ++m_end;
        if (m_end - m_begin > kCapacity) {
            m_begin = m_end - kCapacity;
        }
    }

    // Hands every queued completion to the caller, oldest first, outside the lock.
    template <typename Visitor> void drain(Visitor&& visit) noexcept {
        std::array<Completion, kCapacity> copy{};
        std::size_t count = 0;
        {
            const std::scoped_lock lock(m_lock);
            for (; m_begin != m_end; ++m_begin) {
                copy[count++] = m_items[m_begin % kCapacity];
            }
        }
        for (std::size_t i = 0; i < count; ++i) {
            visit(copy[i]);
        }
    }

private:
    std::mutex m_lock;
    std::array<Completion, kCapacity> m_items{};
    std::size_t m_begin{};
    std::size_t m_end{};
};

inline CompletionQueue completed{};

} // namespace solstice::red_war
