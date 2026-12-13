#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <list>

#include "lob/invariants.hpp"
#include "lob/storage_map.hpp"

using namespace lob;
using ::testing::HasSubstr;

// Each test builds a valid book, corrupts StorageMap internals directly, and expects detection.
namespace {
StorageMap valid_book() {
    StorageMap b;
    b.add({1, Side::Buy, 100, 10});
    b.add({2, Side::Buy, 100, 5});
    b.add({3, Side::Sell, 102, 4});
    return b;
}
}  // namespace

TEST(Invariants, ValidBookPasses) { EXPECT_EQ(check_invariants(valid_book()), ""); }

TEST(Invariants, DetectsCrossedBook) {
    auto b = valid_book();
    b.add({4, Side::Buy, 102, 1});  // storage allows it; the engine must not
    EXPECT_THAT(check_invariants(b), HasSubstr("inv1"));
}

TEST(Invariants, DetectsNonPositiveQty) {
    auto b = valid_book();
    Order& o = b.asks.begin()->second.orders.front();
    b.asks.begin()->second.total -= o.qty;
    o.qty = 0;
    EXPECT_THAT(check_invariants(b), HasSubstr("inv2"));
}

TEST(Invariants, DetectsOrderMissingFromIndex) {
    auto b = valid_book();
    b.index.erase(2);
    EXPECT_THAT(check_invariants(b), HasSubstr("inv3"));
}

TEST(Invariants, DetectsIndexPointingAtEqualOrderOutsideBook) {
    auto b = valid_book();
    std::list<Order> outside{*b.find(2)};
    b.index.at(2) = outside.begin();
    EXPECT_THAT(check_invariants(b), HasSubstr("inv3: index entry for order 2"));
}

TEST(Invariants, DetectsExtraIndexEntry) {
    auto b = valid_book();
    b.index.emplace(99, b.index.at(3));
    EXPECT_THAT(check_invariants(b), HasSubstr("inv3: index holds 4 orders, book holds 3"));
}

TEST(Invariants, DetectsDuplicateInBook) {
    auto b = valid_book();
    auto& lvl = b.bids.begin()->second;
    lvl.orders.push_back(lvl.orders.front());
    lvl.total += lvl.orders.front().qty;
    EXPECT_THAT(check_invariants(b), HasSubstr("appears twice"));
}

TEST(Invariants, DetectsOrderOnWrongLevel) {
    auto b = valid_book();
    b.bids.begin()->second.orders.back().price = 77;
    EXPECT_THAT(check_invariants(b), HasSubstr("wrong level"));
}

TEST(Invariants, DetectsBadAggregate) {
    auto b = valid_book();
    b.bids.begin()->second.total += 1;
    EXPECT_THAT(check_invariants(b), HasSubstr("inv4"));
}

TEST(Invariants, DetectsEmptyLevel) {
    auto b = valid_book();
    b.asks.emplace(105, MapLevel{105});
    EXPECT_THAT(check_invariants(b), HasSubstr("inv5"));
}

TEST(Invariants, DetectsLevelsOutOfOrder) {
    auto b = valid_book();
    // Map key 103 sorts after 102, but the level claims price 101.
    auto& lvl = b.asks.emplace(103, MapLevel{101}).first->second;
    lvl.orders.push_back({8, Side::Sell, 101, 1});
    lvl.total = 1;
    EXPECT_THAT(check_invariants(b), HasSubstr("out of order"));
}
