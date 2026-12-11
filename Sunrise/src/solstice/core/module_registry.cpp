#include "module_registry.h"

namespace solstice::core {

std::string_view status_name(Status status) noexcept {
    switch (status) {
    case Status::ok: return "ok";
    case Status::full: return "full";
    case Status::invalidSpec: return "invalid_spec";
    case Status::duplicate: return "duplicate";
    case Status::missingDependency: return "missing_dependency";
    case Status::cycle: return "cycle";
    case Status::notResolved: return "not_resolved";
    case Status::startFailed: return "start_failed";
    }
    return "unknown";
}

std::string_view state_name(ModuleState state) noexcept {
    switch (state) {
    case ModuleState::registered: return "registered";
    case ModuleState::skipped: return "skipped";
    case ModuleState::started: return "started";
    case ModuleState::failed: return "failed";
    case ModuleState::stopped: return "stopped";
    }
    return "unknown";
}

bool ModuleRegistry::find(std::string_view name, std::size_t& index) const noexcept {
    for (std::size_t i = 0; i < count_; ++i) {
        if (modules_[i].name == name) {
            index = i;
            return true;
        }
    }
    return false;
}

Status ModuleRegistry::add(const ModuleSpec& spec) noexcept {
    if (resolved_) {
        return Status::notResolved;
    }
    if (count_ == kMaxModules) {
        return Status::full;
    }
    if (spec.name.empty() || spec.start == nullptr || spec.dependencyCount > kMaxDependencies) {
        return Status::invalidSpec;
    }
    for (std::size_t d = 0; d < spec.dependencyCount; ++d) {
        if (spec.dependencies[d].empty() || spec.dependencies[d] == spec.name) {
            return Status::invalidSpec;
        }
    }
    std::size_t existing = 0;
    if (find(spec.name, existing)) {
        failed_ = spec.name;
        return Status::duplicate;
    }
    modules_[count_] = spec;
    states_[count_] = ModuleState::registered;
    ++count_;
    return Status::ok;
}

Status ModuleRegistry::resolve() noexcept {
    if (resolved_) {
        return Status::ok;
    }
    // Every dependency has to name a registered module.
    std::array<std::array<std::size_t, kMaxDependencies>, kMaxModules> edges{};
    for (std::size_t i = 0; i < count_; ++i) {
        for (std::size_t d = 0; d < modules_[i].dependencyCount; ++d) {
            if (!find(modules_[i].dependencies[d], edges[i][d])) {
                failed_ = modules_[i].dependencies[d];
                return Status::missingDependency;
            }
        }
    }
    // Kahn's algorithm, always taking the lowest registration index that is ready, so the order
    // is deterministic and stable when nothing depends on anything.
    std::array<bool, kMaxModules> placed{};
    std::size_t placedCount = 0;
    while (placedCount < count_) {
        bool progressed = false;
        for (std::size_t i = 0; i < count_; ++i) {
            if (placed[i]) {
                continue;
            }
            bool ready = true;
            for (std::size_t d = 0; d < modules_[i].dependencyCount && ready; ++d) {
                ready = placed[edges[i][d]];
            }
            if (!ready) {
                continue;
            }
            placed[i] = true;
            order_[placedCount++] = i;
            progressed = true;
            break;
        }
        if (!progressed) {
            for (std::size_t i = 0; i < count_; ++i) {
                if (!placed[i]) {
                    failed_ = modules_[i].name;
                    break;
                }
            }
            return Status::cycle;
        }
    }
    // Dependencies come first in the order, so one pass propagates skips to every dependent.
    for (std::size_t position = 0; position < count_; ++position) {
        const std::size_t i = order_[position];
        bool skip = !modules_[i].enabled;
        for (std::size_t d = 0; d < modules_[i].dependencyCount && !skip; ++d) {
            skip = states_[edges[i][d]] == ModuleState::skipped;
        }
        if (skip) {
            states_[i] = ModuleState::skipped;
        }
    }
    resolved_ = true;
    return Status::ok;
}

Status ModuleRegistry::start(void* context) noexcept {
    if (!resolved_) {
        return Status::notResolved;
    }
    startedCount_ = 0;
    for (std::size_t position = 0; position < count_; ++position) {
        const std::size_t i = order_[position];
        if (states_[i] == ModuleState::skipped) {
            continue;
        }
        if (!modules_[i].start(context)) {
            states_[i] = ModuleState::failed;
            failed_ = modules_[i].name;
            stop(context);
            return Status::startFailed;
        }
        states_[i] = ModuleState::started;
        ++startedCount_;
    }
    return Status::ok;
}

void ModuleRegistry::stop(void* context) noexcept {
    for (std::size_t position = count_; position-- > 0;) {
        const std::size_t i = order_[position];
        if (states_[i] != ModuleState::started) {
            continue;
        }
        if (modules_[i].stop != nullptr) {
            modules_[i].stop(context);
        }
        states_[i] = ModuleState::stopped;
    }
    startedCount_ = 0;
}

ModuleState ModuleRegistry::state_of(std::string_view name) const noexcept {
    std::size_t index = 0;
    return find(name, index) ? states_[index] : ModuleState::registered;
}

} // namespace solstice::core
