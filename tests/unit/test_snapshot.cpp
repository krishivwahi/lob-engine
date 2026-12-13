#include <gtest/gtest.h>

#include <vector>

#include "lob/snapshot.hpp"
#include "lob/storage_map.hpp"

using namespace lob;

TEST(Fnv1a, KnownVectors) {
    EXPECT_EQ(fnv1a(""), 0xcbf29ce484222325ull);
    EXPECT_EQ(fnv1a("a"), 0xaf63dc4c8601ec8cull);
    EXPECT_EQ(fnv1a("foobar"), 0x85944171f73967e8ull);
    EXPECT_EQ(fnv1a("bar", fnv1a("foo")), fnv1a("foobar"));  // incremental == one-shot
}

TEST(Snapshot, EmptyBookIsEmptyText) {
    StorageMap b;
    EXPECT_EQ(snapshot(b), "");
    EXPECT_EQ(snapshot_hash(b), kFnvOffset);
}

TEST(Snapshot, ExactCanonicalText) {
    StorageMap b;
    b.add({7, Side::Sell, 105, 2});
    b.add({3, Side::Buy, 100, 10});
    b.add({1, Side::Buy, 101, 5});
    b.add({9, Side::Sell, 103, 4});
    b.add({2, Side::Buy, 101, 7});
    EXPECT_EQ(snapshot(b),
              "B 101 12 | 1:5 2:7\n"
              "B 100 10 | 3:10\n"
              "A 103 4 | 9:4\n"
              "A 105 2 | 7:2\n");
}

TEST(Snapshot, SameStateSameTextWhateverTheHistory) {
    StorageMap a;
    a.add({1, Side::Buy, 100, 3});
    a.add({2, Side::Sell, 110, 1});

    StorageMap b;
    b.add({5, Side::Sell, 120, 9});
    b.add({2, Side::Sell, 110, 1});
    b.add({1, Side::Buy, 100, 8});
    b.reduce(1, 5);
    b.remove(5);

    EXPECT_EQ(snapshot(a), snapshot(b));
    EXPECT_EQ(snapshot_hash(a), snapshot_hash(b));
}

TEST(Snapshot, HashSeesQueueOrder) {
    StorageMap a, b;
    a.add({1, Side::Buy, 100, 1});
    a.add({2, Side::Buy, 100, 1});
    b.add({2, Side::Buy, 100, 1});
    b.add({1, Side::Buy, 100, 1});
    EXPECT_NE(snapshot_hash(a), snapshot_hash(b));
}

TEST(RunHash, IsEventsThenSnapshot) {
    StorageMap b;
    b.add({1, Side::Buy, 100, 3});
    std::vector<Event> evs{Accepted{1, 1}};
    EXPECT_EQ(run_hash(evs, b), fnv1a(snapshot(b), fnv1a("ACC 1 1\n")));

    std::vector<Event> other{Accepted{1, 2}};
    EXPECT_NE(run_hash(evs, b), run_hash(other, b));
}
