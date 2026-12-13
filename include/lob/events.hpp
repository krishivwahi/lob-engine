#pragma once
#include <format>
#include <string>
#include <variant>

#include "lob/types.hpp"

namespace lob {

enum class RejectReason : std::uint8_t { DuplicateId, UnknownId, BadQty, BadPrice };

struct Accepted {
    Seq seq;
    OrderId id;
    bool operator==(const Accepted&) const = default;
};
struct Rejected {
    Seq seq;
    OrderId id;
    RejectReason reason;
    bool operator==(const Rejected&) const = default;
};
struct Trade {
    Seq seq;
    OrderId maker_id;
    OrderId taker_id;
    Price price;
    Qty qty;
    bool operator==(const Trade&) const = default;
};
struct Cancelled {
    Seq seq;
    OrderId id;
    Qty cancelled_qty;
    bool operator==(const Cancelled&) const = default;
};
struct Expired {  // unfilled remainder of a market order
    Seq seq;
    OrderId id;
    Qty unfilled_qty;
    bool operator==(const Expired&) const = default;
};
struct Modified {
    Seq seq;
    OrderId id;
    Price new_price;
    Qty new_qty;
    bool kept_priority;
    bool operator==(const Modified&) const = default;
};

using Event = std::variant<Accepted, Rejected, Trade, Cancelled, Expired, Modified>;

// Canonical one-line text form; the run hash is computed over these lines (spec 5.2).
inline std::string serialize(const Event& ev) {
    struct V {
        std::string operator()(const Accepted& e) const { return std::format("ACC {} {}\n", e.seq, e.id); }
        std::string operator()(const Rejected& e) const {
            return std::format("REJ {} {} {}\n", e.seq, e.id, static_cast<int>(e.reason));
        }
        std::string operator()(const Trade& e) const {
            return std::format("TRD {} {} {} {} {}\n", e.seq, e.maker_id, e.taker_id, e.price, e.qty);
        }
        std::string operator()(const Cancelled& e) const {
            return std::format("CXL {} {} {}\n", e.seq, e.id, e.cancelled_qty);
        }
        std::string operator()(const Expired& e) const {
            return std::format("EXP {} {} {}\n", e.seq, e.id, e.unfilled_qty);
        }
        std::string operator()(const Modified& e) const {
            return std::format("MOD {} {} {} {} {}\n", e.seq, e.id, e.new_price, e.new_qty, e.kept_priority ? 1 : 0);
        }
    };
    return std::visit(V{}, ev);
}

}  // namespace lob
