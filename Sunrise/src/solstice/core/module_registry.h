#pragma once

#include <array>
#include <cstddef>
#include <string_view>

/**
 * Solstice Core module registry.
 *
 * Modules declare their dependencies by name. The registry checks the graph (duplicates, missing
 * dependencies, cycles), computes one deterministic start order, starts modules in that order and
 * stops the started ones in reverse. A disabled module, and every module that depends on it, is
 * skipped instead of failing the boot. Nothing here allocates or touches the operating system, so
 * the whole contract is covered by unit tests.
 */
namespace solstice::core {

inline constexpr std::size_t kMaxModules = 32;
inline constexpr std::size_t kMaxDependencies = 8;

using StartFunction = bool (*)(void* context) noexcept;
using StopFunction = void (*)(void* context) noexcept;

/** Declaration of one module. Names are borrowed and must outlive the registry. */
struct ModuleSpec {
    std::string_view name;
    std::array<std::string_view, kMaxDependencies> dependencies{};
    std::size_t dependencyCount{};
    StartFunction start{};
    /** Optional. */
    StopFunction stop{};
    /** False skips the module and its dependents, as a feature flag does. */
    bool enabled{true};
};

enum class Status : unsigned char {
    ok,
    full,
    invalidSpec,
    duplicate,
    missingDependency,
    cycle,
    notResolved,
    startFailed,
};

enum class ModuleState : unsigned char {
    registered,
    skipped,
    started,
    failed,
    stopped,
};

[[nodiscard]] std::string_view status_name(Status status) noexcept;
[[nodiscard]] std::string_view state_name(ModuleState state) noexcept;

class ModuleRegistry {
public:
    /** Adds one module. Refused once resolved, when full, invalid or duplicated. */
    [[nodiscard]] Status add(const ModuleSpec& spec) noexcept;

    /**
     * Validates the graph and fixes the start order: dependencies first, ties broken by
     * registration order. Marks disabled modules and their dependents as skipped.
     */
    [[nodiscard]] Status resolve() noexcept;

    /**
     * Starts every enabled module in order. On the first failure it stops the modules already
     * started, in reverse, and reports the failing module through `failed_module`.
     */
    [[nodiscard]] Status start(void* context) noexcept;

    /** Stops started modules in reverse start order. Safe to call more than once. */
    void stop(void* context) noexcept;

    [[nodiscard]] std::size_t size() const noexcept { return count_; }
    /** @return Module index at one start-order position, valid after `resolve`. */
    [[nodiscard]] std::size_t order_at(std::size_t position) const noexcept { return order_[position]; }
    [[nodiscard]] std::string_view name_at(std::size_t index) const noexcept {
        return modules_[index].name;
    }
    [[nodiscard]] ModuleState state_at(std::size_t index) const noexcept { return states_[index]; }
    /** @return State of the named module, or `registered` when the name is unknown. */
    [[nodiscard]] ModuleState state_of(std::string_view name) const noexcept;
    /** @return Name of the module that failed `start`, the missing dependency, or a cycle member. */
    [[nodiscard]] std::string_view failed_module() const noexcept { return failed_; }

private:
    [[nodiscard]] bool find(std::string_view name, std::size_t& index) const noexcept;

    std::array<ModuleSpec, kMaxModules> modules_{};
    std::array<ModuleState, kMaxModules> states_{};
    std::array<std::size_t, kMaxModules> order_{};
    std::size_t count_{};
    std::size_t startedCount_{};
    std::string_view failed_{};
    bool resolved_{};
};

} // namespace solstice::core
