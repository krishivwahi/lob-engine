#pragma once
#include <cstddef>
#include <format>
#include <optional>
#include <string>
#include <unordered_set>

#include "lob/types.hpp"

namespace lob {

// Checks spec 6.2 invariants 1-5 on any storage variant by walking the whole book.
// Returns "" if the book is valid, otherwise a description of the first violation.
// Invariant 6 (quantity ledger) needs per-order history, so it lives with the test harness's ledger.
template <class Storage>
std::string check_invariants(const Storage& book) {
    std::string err;
    auto fail = [&](std::string msg) {
        if (err.empty()) err = std::move(msg);
    };

    std::size_t in_book = 0;
    std::unordered_set<OrderId> seen;
    for (Side s : {Side::Buy, Side::Sell}) {
        std::optional<Price> prev;
        book.for_each_level(s, [&](const auto& lvl) {
            if (prev && (s == Side::Buy ? lvl.price >= *prev : lvl.price <= *prev))
                fail(std::format("levels out of order: {} after {}", lvl.price, *prev));
            prev = lvl.price;
            Qty sum = 0;
            std::size_t n = 0;
            for (const Order& o : lvl.orders) {
                ++n;
                sum += o.qty;
                if (o.qty <= 0) fail(std::format("inv2: order {} has remaining qty {}", o.id, o.qty));
                if (o.side != s || o.price != lvl.price)
                    fail(std::format("inv3: order {} sits on the wrong level ({})", o.id, lvl.price));
                if (!seen.insert(o.id).second) fail(std::format("inv3: order {} appears twice in the book", o.id));
                const Order* idx = book.find(o.id);
                // By address: an equal-valued order outside the book is still a broken index.
                if (idx != &o) fail(std::format("inv3: index entry for order {} does not match the book", o.id));
            }
            in_book += n;
            if (n == 0) fail(std::format("inv5: empty level at {}", lvl.price));
            if (sum != lvl.total)
                fail(std::format("inv4: level {} aggregate {} != sum of orders {}", lvl.price, lvl.total, sum));
        });
    }
    // Every book order is in the index with distinct ids, so equal counts means the sets are equal.
    if (in_book != book.size())
        fail(std::format("inv3: index holds {} orders, book holds {}", book.size(), in_book));

    const auto* bid = book.best(Side::Buy);
    const auto* ask = book.best(Side::Sell);
    if (bid && ask && bid->price >= ask->price)
        fail(std::format("inv1: book crossed, best bid {} >= best ask {}", bid->price, ask->price));
    return err;
}

}  // namespace lob
