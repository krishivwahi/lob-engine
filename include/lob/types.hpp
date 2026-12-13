#pragma once
#include <cstdint>

namespace lob {

using OrderId = std::uint64_t;  // client-supplied, unique among live orders
using Price = std::int64_t;     // integer ticks; no floating-point prices anywhere
using Qty = std::int64_t;       // signed so a negative input is detectable, not wrapped
using Seq = std::uint64_t;      // global event sequence number, assigned by the engine

enum class Side : std::uint8_t { Buy, Sell };

// A resting order. qty is the remaining quantity.
struct Order {
    OrderId id;
    Side side;
    Price price;
    Qty qty;
    bool operator==(const Order&) const = default;
};

}  // namespace lob
