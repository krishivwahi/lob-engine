#pragma once
#include <variant>

#include "lob/types.hpp"

namespace lob {

struct NewLimit {
    OrderId id;
    Side side;
    Price price;
    Qty qty;
    bool operator==(const NewLimit&) const = default;
};
struct NewMarket {
    OrderId id;
    Side side;
    Qty qty;
    bool operator==(const NewMarket&) const = default;
};
struct Cancel {
    OrderId id;
    bool operator==(const Cancel&) const = default;
};
struct Modify {
    OrderId id;
    Price new_price;
    Qty new_qty;  // the new *remaining* quantity
    bool operator==(const Modify&) const = default;
};

using Command = std::variant<NewLimit, NewMarket, Cancel, Modify>;

}  // namespace lob
