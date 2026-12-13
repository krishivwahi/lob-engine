#include <gtest/gtest.h>

#include <type_traits>
#include <utility>
#include <vector>

#include "lob/invariants.hpp"
#include "lob/storage_map.hpp"

using namespace lob;

// A copy's index would point into the original's lists.
static_assert(!std::is_copy_constructible_v<StorageMap>);
static_assert(!std::is_copy_assignable_v<StorageMap>);

namespace {
std::vector<OrderId> ids_at(const StorageMap& b, Side s, Price p) {
    std::vector<OrderId> out;
    b.for_each_level(s, [&](const auto& lvl) {
        if (lvl.price == p)
            for (const Order& o : lvl.orders) out.push_back(o.id);
    });
    return out;
}
}  // namespace

TEST(StorageMap, EmptyBook) {
    StorageMap b;
    EXPECT_EQ(b.best(Side::Buy), nullptr);
    EXPECT_EQ(b.best(Side::Sell), nullptr);
    EXPECT_EQ(b.find(1), nullptr);
    EXPECT_EQ(b.size(), 0u);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, AddTracksBestOnBothSidesAndFifo) {
    StorageMap b;
    b.add({1, Side::Buy, 100, 10});
    b.add({2, Side::Buy, 101, 5});
    b.add({3, Side::Buy, 101, 7});
    b.add({4, Side::Sell, 105, 3});
    b.add({5, Side::Sell, 103, 4});

    ASSERT_NE(b.best(Side::Buy), nullptr);
    EXPECT_EQ(b.best(Side::Buy)->price, 101);
    EXPECT_EQ(b.best(Side::Buy)->total, 12);
    EXPECT_EQ(b.front(*b.best(Side::Buy)).id, 2u);
    EXPECT_EQ(b.best(Side::Sell)->price, 103);
    EXPECT_EQ(ids_at(b, Side::Buy, 101), (std::vector<OrderId>{2, 3}));
    EXPECT_EQ(*b.find(3), (Order{3, Side::Buy, 101, 7}));
    EXPECT_EQ(b.size(), 5u);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, ReducePartialKeepsPlace) {
    StorageMap b;
    b.add({1, Side::Sell, 100, 10});
    b.add({2, Side::Sell, 100, 10});
    b.reduce(1, 4);
    EXPECT_EQ(b.find(1)->qty, 6);
    EXPECT_EQ(b.best(Side::Sell)->total, 16);
    EXPECT_EQ(b.front(*b.best(Side::Sell)).id, 1u);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, ReduceToZeroRemovesOrderAndEmptyLevel) {
    StorageMap b;
    b.add({1, Side::Sell, 100, 10});
    b.add({2, Side::Sell, 101, 10});
    b.reduce(1, 10);
    EXPECT_EQ(b.find(1), nullptr);
    EXPECT_EQ(b.best(Side::Sell)->price, 101);
    EXPECT_EQ(b.size(), 1u);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, ReduceOnBuySide) {
    StorageMap b;
    b.add({1, Side::Buy, 100, 10});
    b.add({2, Side::Buy, 99, 5});
    b.reduce(1, 4);
    EXPECT_EQ(b.find(1)->qty, 6);
    EXPECT_EQ(b.best(Side::Buy)->total, 6);
    EXPECT_EQ(check_invariants(b), "");
    b.reduce(1, 6);
    EXPECT_EQ(b.find(1), nullptr);
    EXPECT_EQ(b.best(Side::Buy)->price, 99);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, RemoveFrontMovesFrontToNextOrder) {
    StorageMap b;
    for (OrderId id = 1; id <= 3; ++id) b.add({id, Side::Sell, 100, 1});
    b.remove(1);
    EXPECT_EQ(b.front(*b.best(Side::Sell)).id, 2u);
    EXPECT_EQ(b.find(1), nullptr);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, MovedBookStaysUsable) {
    StorageMap a;
    a.add({1, Side::Buy, 100, 10});
    a.add({2, Side::Buy, 100, 5});
    a.add({3, Side::Sell, 102, 4});
    StorageMap b = std::move(a);
    EXPECT_EQ(check_invariants(b), "");
    b.remove(1);
    b.reduce(2, 1);
    b.add({4, Side::Sell, 102, 1});
    EXPECT_EQ(b.front(*b.best(Side::Buy)), (Order{2, Side::Buy, 100, 4}));
    EXPECT_EQ(ids_at(b, Side::Sell, 102), (std::vector<OrderId>{3, 4}));
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, RemoveFromMiddleKeepsFifoOfOthers) {
    StorageMap b;
    for (OrderId id = 1; id <= 3; ++id) b.add({id, Side::Buy, 99, 1});
    b.remove(2);
    EXPECT_EQ(ids_at(b, Side::Buy, 99), (std::vector<OrderId>{1, 3}));
    EXPECT_EQ(b.best(Side::Buy)->total, 2);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, RemoveLastOrderRemovesLevel) {
    StorageMap b;
    b.add({1, Side::Buy, 99, 1});
    b.remove(1);
    EXPECT_EQ(b.best(Side::Buy), nullptr);
    EXPECT_EQ(b.size(), 0u);
    EXPECT_EQ(check_invariants(b), "");
}

TEST(StorageMap, IdCanBeReusedAfterRemoval) {
    StorageMap b;
    b.add({1, Side::Buy, 99, 1});
    b.remove(1);
    b.add({1, Side::Sell, 120, 2});
    EXPECT_EQ(*b.find(1), (Order{1, Side::Sell, 120, 2}));
    EXPECT_EQ(check_invariants(b), "");
}
