#include <algorithm>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <tuple>
#include <utility>

#include "../tables/definition_index_table.h"
#include "internal.h"

namespace sunrise::middleware::content::packages::table_merge::internal {
namespace {

using Bytes = std::span<const std::byte>;
/** One index space: a table tag and the descriptor offset of its array. */
using TargetKey = std::pair<std::uint32_t, std::uint32_t>;

/** A site width counts bytes; its range counts bits. */
constexpr std::uint32_t kBitsPerByte = 8;

/** @return The top-level append op at `descriptor` one input declares, or null. */
[[nodiscard]] const OpRecord*
top_op(const Input& input, std::uint32_t entryIndex, std::uint32_t descriptor) noexcept {
    const Entry* entry = entry_of(input, entryIndex);
    if (entry == nullptr) {
        return nullptr;
    }
    const auto found = std::find_if(entry->ops.begin(), entry->ops.end(), [&](const OpRecord& op) {
        return op.parentOp == kTopLevelOp && op.kind == OpKind::append
               && op.descriptorOffset == descriptor;
    });
    return found == entry->ops.end() ? nullptr : &*found;
}

/** @return The smallest and largest value one site can hold. */
[[nodiscard]] std::pair<std::int64_t, std::int64_t> site_range(const SiteRecord& site) noexcept {
    const std::uint32_t bits = site.width * kBitsPerByte;
    if ((site.flags & kSignedSite) != 0) {
        const std::int64_t half = std::int64_t{1} << (bits - 1);
        return {-half, half - 1};
    }
    return {0, (std::int64_t{1} << bits) - 1};
}

/** @return The site value at its width and sign. The caller has checked the bounds. */
[[nodiscard]] std::int64_t read_site(Bytes bytes, const SiteRecord& site) noexcept {
    std::uint32_t raw = 0;
    std::memcpy(&raw, bytes.data() + site.offset, site.width);
    const std::uint32_t bits = site.width * kBitsPerByte;
    const std::int64_t value = raw;
    // Sign-extend from the site's own width.
    const bool negative = (site.flags & kSignedSite) != 0 && ((raw >> (bits - 1)) & 1U) != 0;
    return negative ? value - (std::int64_t{1} << bits) : value;
}

/** @return The [stockCount, modCount) range a site must name a row in. */
[[nodiscard]] std::pair<std::uint32_t, std::uint32_t>
row_range(const Sidecar& sidecar, const Entry& entry, const SiteRecord& site) noexcept {
    if ((site.target & kOpLocalTarget) != 0) {
        const OpRecord& op = entry.ops[site.target & kOpLocalMask];
        return {op.stockCount, op.modCount};
    }
    const TargetRecord& target = sidecar.targets()[site.target];
    return {target.stockCount, target.modCount};
}

/** Plans the row shifts across every entry in a merge. */
class Planner final {
public:
    Planner(std::span<const EntryInputs> entries, Shifts& shifts) noexcept
        : entries_(entries), shifts_(shifts) {}

    /** @param failedTable Receives the tag of the table that failed. @return ok, or why. */
    [[nodiscard]] Status run(std::uint32_t& failedTable) {
        const Status status = collect(failedTable);
        if (status != Status::ok) {
            return status;
        }
        const Status folded = fold(failedTable);
        if (folded != Status::ok) {
            return folded;
        }
        for (const auto& [target, stockCount] : stockCounts_) {
            const Status shifted = shift(target, stockCount);
            if (shifted != Status::ok) {
                failedTable = target.first;
                return shifted;
            }
        }
        return check_pairs(failedTable);
    }

private:
    Status collect(std::uint32_t& failedTable);
    Status fold(std::uint32_t& failedTable);
    Status fold_keyed(const EntryInputs& entry,
                      std::uint32_t descriptor,
                      std::map<std::size_t, std::vector<std::uint32_t>>& maps,
                      std::uint32_t& count) const;
    [[nodiscard]] const OpRecord* any_top_op(std::uint32_t tag, std::uint32_t descriptor) const;
    Status shift(const TargetKey& target, std::uint32_t stockCount);
    Status check_pairs(std::uint32_t& failedTable) const;

    std::span<const EntryInputs> entries_;
    Shifts& shifts_;
    std::map<std::pair<std::uint16_t, std::uint32_t>, const EntryInputs*> byEntry_;
    std::map<TargetKey, std::uint32_t> stockCounts_;
    /** Each mod's final count per target, keyed (tag, descriptor, mod). */
    std::map<std::tuple<std::uint32_t, std::uint32_t, std::size_t>, std::uint32_t> records_;
};

/** Indexes the entries and every mod's target records; one target keeps one stock count. */
Status Planner::collect(std::uint32_t& failedTable) {
    std::set<std::pair<std::size_t, const Sidecar*>> seen;
    for (const EntryInputs& entry : entries_) {
        byEntry_.try_emplace({entry.packageId, entry.entryIndex}, &entry);
        for (const Input& input : entry.inputs) {
            // One sidecar serves every entry of its package, so its targets are read once.
            if (input.sidecar == nullptr || !seen.insert({input.mod, input.sidecar}).second) {
                continue;
            }
            for (const TargetRecord& target : input.sidecar->targets()) {
                const TargetKey key{target.tableTag, target.descriptorOffset};
                const auto stock = stockCounts_.try_emplace(key, target.stockCount).first;
                const auto record =
                    records_.try_emplace({key.first, key.second, input.mod}, target.modCount);
                if (stock->second != target.stockCount || record.first->second != target.modCount) {
                    failedTable = key.first;
                    return Status::mismatch;
                }
            }
        }
    }
    return Status::ok;
}

/**
 * Numbers the rows of every fold op. A keyed op folds a row into the first row an earlier mod
 * added with its key; an op without a key folds as its pair group's keyed op does.
 */
Status Planner::fold(std::uint32_t& failedTable) {
    std::map<std::uint32_t, std::map<std::size_t, std::vector<std::uint32_t>>> groups;
    std::vector<std::tuple<std::uint32_t, std::uint32_t, std::uint32_t>> followers;
    for (const EntryInputs& entry : entries_) {
        const std::uint32_t tag = tag_of(entry.packageId, entry.entryIndex);
        std::set<std::uint32_t> descriptors;
        for (const Input& input : entry.inputs) {
            const Entry* spec = entry_of(input, entry.entryIndex);
            if (spec == nullptr) {
                continue;
            }
            for (const OpRecord& op : spec->ops) {
                if (op.parentOp == kTopLevelOp && op.kind == OpKind::append
                    && (op.flags & kFold) != 0) {
                    descriptors.insert(op.descriptorOffset);
                }
            }
        }
        for (const std::uint32_t descriptor : descriptors) {
            // Every declaring mod folds the same way.
            int keyed = -1;
            std::uint32_t group = 0;
            for (const Input& input : entry.inputs) {
                const OpRecord* op = top_op(input, entry.entryIndex, descriptor);
                if (op == nullptr) {
                    continue;
                }
                const int hasKey = op->keyWidth != 0 ? 1 : 0;
                if ((op->flags & kFold) == 0 || (keyed != -1 && keyed != hasKey)) {
                    failedTable = tag;
                    return Status::mismatch;
                }
                keyed = hasKey;
                group = op->pairGroup;
            }
            if (keyed == 0) {
                followers.emplace_back(tag, descriptor, group);
                continue;
            }
            std::map<std::size_t, std::vector<std::uint32_t>> maps;
            std::uint32_t count = 0;
            const Status status = fold_keyed(entry, descriptor, maps, count);
            if (status != Status::ok) {
                failedTable = tag;
                return status;
            }
            for (const auto& [mod, map] : maps) {
                shifts_.set_fold(mod, tag, descriptor, map);
            }
            shifts_.set_fold_count(tag, descriptor, count);
            // One keyed fold leads each pair group.
            if (group != 0 && !groups.try_emplace(group, std::move(maps)).second) {
                failedTable = tag;
                return Status::unsupported;
            }
        }
    }
    for (const auto& [tag, descriptor, group] : followers) {
        const auto found = groups.find(group);
        const OpRecord* op = any_top_op(tag, descriptor);
        if (found == groups.end() || op == nullptr) {
            failedTable = tag;
            return Status::unsupported;
        }
        std::uint32_t count = op->stockCount;
        for (const auto& [mod, map] : found->second) {
            shifts_.set_fold(mod, tag, descriptor, map);
            for (const std::uint32_t row : map) {
                count = (std::max)(count, row + 1);
            }
        }
        shifts_.set_fold_count(tag, descriptor, count);
    }
    return Status::ok;
}

/** Folds one keyed op by its u32 key. @param count Receives the merged row count. */
Status Planner::fold_keyed(const EntryInputs& entry,
                           std::uint32_t descriptor,
                           std::map<std::size_t, std::vector<std::uint32_t>>& maps,
                           std::uint32_t& count) const {
    std::map<std::uint32_t, std::uint32_t> keys;
    bool started = false;
    for (const Input& input : entry.inputs) {
        const OpRecord* op = top_op(input, entry.entryIndex, descriptor);
        if (op == nullptr) {
            continue;
        }
        const Shape* shape = input.sidecar->shape(op->shape);
        tables::Array array{};
        if (shape == nullptr
            || !tables::find_optional_array_at(input.bytes, op->descriptorOffset, array)
            || array.count != op->modCount) {
            return Status::format;
        }
        if (!started) {
            count = op->stockCount;
            started = true;
        }
        std::map<std::uint32_t, std::uint32_t> fresh;
        std::vector<std::uint32_t> map;
        map.reserve(op->modCount - op->stockCount);
        for (std::uint32_t row = op->stockCount; row < op->modCount; ++row) {
            const std::uint64_t at =
                array.dataOffset + std::uint64_t{row} * shape->stride + op->keyOffset;
            if (at + sizeof(std::uint32_t) > input.bytes.size()) {
                return Status::format;
            }
            const auto key = load<std::uint32_t>(input.bytes, static_cast<std::size_t>(at));
            const auto known = keys.find(key);
            if (known != keys.end()) {
                map.push_back(known->second);
            } else {
                map.push_back(count);
                fresh.try_emplace(key, count);
                ++count;
            }
        }
        keys.insert(fresh.begin(), fresh.end());
        maps[input.mod] = std::move(map);
    }
    return Status::ok;
}

/** @return The top-level append op at `descriptor` of the entry `tag`, from any input, or null. */
const OpRecord* Planner::any_top_op(std::uint32_t tag, std::uint32_t descriptor) const {
    if (tag < reader::layout::kTagBase) {
        return nullptr;
    }
    const std::uint32_t package = reader::layout::package_of(tag);
    if (package > (std::numeric_limits<std::uint16_t>::max)()) {
        return nullptr;
    }
    const auto found =
        byEntry_.find({static_cast<std::uint16_t>(package), reader::layout::entry_of_tag(tag)});
    if (found == byEntry_.end()) {
        return nullptr;
    }
    for (const Input& input : found->second->inputs) {
        if (const OpRecord* op = top_op(input, found->second->entryIndex, descriptor)) {
            return op;
        }
    }
    return nullptr;
}

/**
 * Gives every contributor to one target the rows that earlier contributors added.
 * @return ok, mismatch when counts disagree, or limit when the merged count is too large.
 */
Status Planner::shift(const TargetKey& target, std::uint32_t stockCount) {
    const std::uint32_t tag = target.first;
    if (tag < reader::layout::kTagBase) {
        return Status::mismatch;
    }
    const std::uint32_t package = reader::layout::package_of(tag);
    if (package > (std::numeric_limits<std::uint16_t>::max)()) {
        return Status::mismatch;
    }
    const auto found =
        byEntry_.find({static_cast<std::uint16_t>(package), reader::layout::entry_of_tag(tag)});
    const auto first = records_.lower_bound({tag, target.second, 0});
    const auto inTarget = [&](const auto& record) {
        return record != records_.end() && std::get<0>(record->first) == tag
               && std::get<1>(record->first) == target.second;
    };
    // An entry outside the merge has one contributor at most, so nothing moves.
    // Its count changes in one mod's records at most.
    if (found == byEntry_.end()) {
        std::size_t changed = 0;
        for (auto record = first; inTarget(record); ++record) {
            changed += record->second != stockCount ? 1U : 0U;
        }
        return changed > 1 ? Status::mismatch : Status::ok;
    }
    std::uint64_t added = 0;
    const OpRecord* declared = nullptr;
    std::map<std::size_t, std::uint32_t> carried;
    // A folded target's rows keep the numbers its fold gives them.
    const std::uint32_t* folded = shifts_.fold_count(tag, target.second);
    for (const Input& input : found->second->inputs) {
        if (added != 0 && folded == nullptr) {
            shifts_.set(input.mod, tag, target.second, static_cast<std::uint32_t>(added));
        }
        const OpRecord* op = top_op(input, found->second->entryIndex, target.second);
        if (op == nullptr) {
            continue;
        }
        // Every declaring mod must give the same limit.
        declared = declared == nullptr ? op : declared;
        if (op->stockCount != stockCount || op->limit != declared->limit) {
            return Status::mismatch;
        }
        added += op->modCount - op->stockCount;
        carried[input.mod] = op->modCount;
    }
    if (folded != nullptr) {
        added = *folded - stockCount;
    }
    if (declared != nullptr && stockCount + added > declared->limit) {
        return Status::limit;
    }
    // Each mod's own count must match the op it ships, or the stock count when it ships none.
    for (auto record = first; inTarget(record); ++record) {
        const auto own = carried.find(std::get<2>(record->first));
        if (record->second != (own == carried.end() ? stockCount : own->second)) {
            return Status::mismatch;
        }
    }
    return Status::ok;
}

/**
 * Checks that each mod adds the same row count to every member of each pair group.
 * A member a mod does not change counts as 0.
 * @return ok, or pairs with the tag of the member that disagrees.
 */
Status Planner::check_pairs(std::uint32_t& failedTable) const {
    std::map<std::uint32_t, std::set<TargetKey>> members;
    std::map<std::pair<std::uint32_t, std::size_t>, std::map<TargetKey, std::uint32_t>> added;
    std::set<std::pair<std::size_t, const Sidecar*>> seen;
    // Every entry of each sidecar counts, so a member outside the merge is still checked.
    for (const EntryInputs& entry : entries_) {
        for (const Input& input : entry.inputs) {
            if (input.sidecar == nullptr || !seen.insert({input.mod, input.sidecar}).second) {
                continue;
            }
            for (const Entry& spec : input.sidecar->entries()) {
                const std::uint32_t tag =
                    tag_of(input.sidecar->header().packageId, spec.header.entryIndex);
                for (const OpRecord& op : spec.ops) {
                    if (op.parentOp != kTopLevelOp || op.kind != OpKind::append
                        || op.pairGroup == 0) {
                        continue;
                    }
                    members[op.pairGroup].insert({tag, op.descriptorOffset});
                    added[{op.pairGroup, input.mod}][{tag, op.descriptorOffset}] =
                        op.modCount - op.stockCount;
                }
            }
        }
    }
    for (const auto& [key, counts] : added) {
        const auto& group = members.at(key.first);
        const auto first = counts.find(*group.begin());
        const std::uint32_t expected = first == counts.end() ? 0 : first->second;
        for (const TargetKey& member : group) {
            const auto own = counts.find(member);
            if ((own == counts.end() ? 0 : own->second) != expected) {
                failedTable = member.first;
                return Status::pairs;
            }
        }
    }
    return Status::ok;
}

} // namespace

/** Plans every mod's shift for every target, from the sidecars only. */
Status
plan_shifts(std::span<const EntryInputs> entries, Shifts& shifts, std::uint32_t& failedTable) {
    failedTable = 0;
    shifts.clear();
    Planner planner(entries, shifts);
    return planner.run(failedTable);
}

/** Checks that every site value names a row its mod added. */
Status check_sites(const Input& input, std::uint32_t entryIndex) noexcept {
    const Entry* entry = entry_of(input, entryIndex);
    if (entry == nullptr) {
        return Status::ok;
    }
    for (const SiteRecord& site : entry->sites) {
        // Only append rows keep their numbers; sorted map rows move by key.
        const bool local = (site.target & kOpLocalTarget) != 0;
        if (std::uint64_t{site.offset} + site.width > input.bytes.size()
            || (local && entry->ops[site.target & kOpLocalMask].kind != OpKind::append)) {
            return Status::sites;
        }
        const auto [first, end] = row_range(*input.sidecar, *entry, site);
        const std::int64_t value = read_site(input.bytes, site);
        if (value < first || value >= end) {
            return Status::sites;
        }
    }
    return Status::ok;
}

/** Adds each site's planned shift in place. */
Status shift_sites(const Input& input,
                   std::uint32_t entryIndex,
                   const Shifts& shifts,
                   std::span<const std::uint32_t> opLocalShifts,
                   std::vector<std::byte>& copy) {
    const Entry* entry = entry_of(input, entryIndex);
    if (entry == nullptr) {
        return Status::ok;
    }
    for (const SiteRecord& site : entry->sites) {
        // A folded target names each added row's merged row.
        const std::vector<std::uint32_t>* map = nullptr;
        std::uint32_t stock = 0;
        if ((site.target & kOpLocalTarget) != 0) {
            const OpRecord& op = entry->ops[site.target & kOpLocalMask];
            if (op.parentOp == kTopLevelOp) {
                map = shifts.fold(input.mod,
                                  tag_of(input.sidecar->header().packageId, entryIndex),
                                  op.descriptorOffset);
                stock = op.stockCount;
            }
        } else {
            const TargetRecord& target = input.sidecar->targets()[site.target];
            map = shifts.fold(input.mod, target.tableTag, target.descriptorOffset);
            stock = target.stockCount;
        }
        if (map != nullptr) {
            if (std::uint64_t{site.offset} + site.width > copy.size()) {
                return Status::format;
            }
            const std::int64_t value = read_site(copy, site);
            if (value < stock) {
                continue;
            }
            const auto index = static_cast<std::uint64_t>(value - stock);
            if (index >= map->size()) {
                return Status::sites;
            }
            const std::uint32_t merged = (*map)[index];
            if (merged > site_range(site).second) {
                return Status::limit;
            }
            std::memcpy(copy.data() + site.offset, &merged, site.width);
            continue;
        }
        std::uint32_t rows = 0;
        if ((site.target & kOpLocalTarget) != 0) {
            const std::size_t op = site.target & kOpLocalMask;
            rows = op < opLocalShifts.size() ? opLocalShifts[op] : 0;
        } else {
            const TargetRecord& target = input.sidecar->targets()[site.target];
            rows = shifts.get(input.mod, target.tableTag, target.descriptorOffset);
        }
        if (rows == 0) {
            continue;
        }
        if (std::uint64_t{site.offset} + site.width > copy.size()) {
            return Status::format;
        }
        const std::int64_t value = read_site(copy, site) + rows;
        if (value > site_range(site).second) {
            return Status::limit;
        }
        // Little-endian two's complement: the low `width` bytes are the value.
        const auto raw = static_cast<std::uint32_t>(value);
        std::memcpy(copy.data() + site.offset, &raw, site.width);
    }
    return Status::ok;
}

} // namespace sunrise::middleware::content::packages::table_merge::internal
