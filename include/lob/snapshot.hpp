#pragma once
#include <cstdint>
#include <format>
#include <iterator>
#include <span>
#include <string>
#include <string_view>

#include "lob/events.hpp"
#include "lob/types.hpp"

namespace lob {

inline constexpr std::uint64_t kFnvOffset = 14695981039346656037ull;
inline constexpr std::uint64_t kFnvPrime = 1099511628211ull;

// 64-bit FNV-1a. Pass a previous result as `h` to hash incrementally.
inline std::uint64_t fnv1a(std::string_view s, std::uint64_t h = kFnvOffset) {
    for (unsigned char c : s) {
        h ^= c;
        h *= kFnvPrime;
    }
    return h;
}

// Canonical snapshot (spec 5.2): bids high->low, then asks low->high, one line per level:
//   B <price> <aggregate_qty> | <id>:<remaining> <id>:<remaining> ...
template <class Storage>
std::string snapshot(const Storage& book) {
    std::string out;
    auto side = [&](Side s, char tag) {
        book.for_each_level(s, [&](const auto& lvl) {
            std::format_to(std::back_inserter(out), "{} {} {} |", tag, lvl.price, lvl.total);
            for (const Order& o : lvl.orders) std::format_to(std::back_inserter(out), " {}:{}", o.id, o.qty);
            out += '\n';
        });
    };
    side(Side::Buy, 'B');
    side(Side::Sell, 'A');
    return out;
}

template <class Storage>
std::uint64_t snapshot_hash(const Storage& book) {
    return fnv1a(snapshot(book));
}

// FNV-1a over the serialized event stream, then the final snapshot.
template <class Storage>
std::uint64_t run_hash(std::span<const Event> events, const Storage& final_book) {
    std::uint64_t h = kFnvOffset;
    for (const Event& e : events) h = fnv1a(serialize(e), h);
    return fnv1a(snapshot(final_book), h);
}

}  // namespace lob
