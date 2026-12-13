#pragma once
#include <cassert>
#include <cstddef>
#include <functional>
#include <list>
#include <map>
#include <unordered_map>

#include "lob/types.hpp"

namespace lob {

// Storage interface (spec 5.1), shared by every variant:
//   add(order)              append to the back of its price level (precondition: qty > 0, id not live)
//   reduce(id, by)          lower remaining qty by `by`; removes the order at 0 (precondition: 0 < by <= qty)
//   remove(id)              remove an order entirely (precondition: id live)
//   find(id)                pointer to the order actually in the book (never a copy), or nullptr
//   best(side)              const Level* of the best level, or nullptr
//   front(level)            oldest order at a level
//   for_each_level(side,f)  f(const Level&), best price first
//   size()                  number of live orders (used by the invariant checker only)
// A Level exposes `price`, `total` (aggregate remaining qty) and `orders` (iterable of Order, front first).
// Matching and priority policy never live here.

struct MapLevel {
    Price price;
    Qty total = 0;
    std::list<Order> orders{};
};

// V0: reference storage. Members are public so invariant tests can corrupt a book on purpose.
// Move-only: `index` holds iterators into the level lists, so a copy would point into the original.
struct StorageMap {
    using Level = MapLevel;

    std::map<Price, Level, std::greater<>> bids;  // highest first
    std::map<Price, Level> asks;                  // lowest first
    std::unordered_map<OrderId, std::list<Order>::iterator> index;

    StorageMap() = default;
    StorageMap(const StorageMap&) = delete;
    StorageMap& operator=(const StorageMap&) = delete;
    StorageMap(StorageMap&&) = default;
    StorageMap& operator=(StorageMap&&) = default;

    void add(const Order& o) {
        assert(o.qty > 0 && !index.contains(o.id));
        on_side(o.side, [&](auto& levels) {
            Level& lvl = levels.try_emplace(o.price, Level{o.price}).first->second;
            lvl.total += o.qty;
            index.emplace(o.id, lvl.orders.insert(lvl.orders.end(), o));
        });
    }

    void reduce(OrderId id, Qty by) {
        auto it = index.find(id);
        assert(it != index.end() && by > 0 && by <= it->second->qty);
        Order& o = *it->second;
        if (by == o.qty) return remove(id);
        o.qty -= by;
        on_side(o.side, [&](auto& levels) {
            auto lit = levels.find(o.price);
            assert(lit != levels.end());
            lit->second.total -= by;
        });
    }

    void remove(OrderId id) {
        auto it = index.find(id);
        assert(it != index.end());
        auto oit = it->second;
        on_side(oit->side, [&](auto& levels) {
            auto lit = levels.find(oit->price);
            assert(lit != levels.end());
            lit->second.total -= oit->qty;
            lit->second.orders.erase(oit);
            if (lit->second.orders.empty()) levels.erase(lit);
        });
        index.erase(it);
    }

    const Order* find(OrderId id) const {
        auto it = index.find(id);
        return it == index.end() ? nullptr : &*it->second;
    }

    const Level* best(Side s) const {
        if (s == Side::Buy) return bids.empty() ? nullptr : &bids.begin()->second;
        return asks.empty() ? nullptr : &asks.begin()->second;
    }

    const Order& front(const Level& lvl) const { return lvl.orders.front(); }

    template <class F>
    void for_each_level(Side s, F&& f) const {
        if (s == Side::Buy)
            for (const auto& [p, lvl] : bids) f(lvl);
        else
            for (const auto& [p, lvl] : asks) f(lvl);
    }

    std::size_t size() const { return index.size(); }

private:
    template <class F>
    void on_side(Side s, F&& f) {
        if (s == Side::Buy)
            f(bids);
        else
            f(asks);
    }
};

}  // namespace lob
