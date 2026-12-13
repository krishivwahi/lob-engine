#include <gtest/gtest.h>

#include "lob/events.hpp"

using namespace lob;

TEST(Events, SerializeEachKind) {
    EXPECT_EQ(serialize(Accepted{1, 42}), "ACC 1 42\n");
    EXPECT_EQ(serialize(Rejected{2, 42, RejectReason::BadPrice}), "REJ 2 42 3\n");
    EXPECT_EQ(serialize(Trade{3, 7, 42, 100, 5}), "TRD 3 7 42 100 5\n");
    EXPECT_EQ(serialize(Cancelled{4, 7, 2}), "CXL 4 7 2\n");
    EXPECT_EQ(serialize(Expired{5, 42, 1}), "EXP 5 42 1\n");
    EXPECT_EQ(serialize(Modified{6, 7, 99, 3, true}), "MOD 6 7 99 3 1\n");
}
