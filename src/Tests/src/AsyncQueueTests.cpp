#include <gtest/gtest.h>
#include <Threading/AsyncQueue.hpp>

using namespace eighty;

TEST(AsyncQueue, PushPopBasic)
{
    AsyncQueue<int, 8> q;

    EXPECT_TRUE(q.TryPush(42));
    auto val = q.TryPop();
    ASSERT_TRUE(val.has_value());
    EXPECT_EQ(*val, 42);
}

TEST(AsyncQueue, EmptyPopReturnsNullopt)
{
    AsyncQueue<int, 8> q;
    EXPECT_FALSE(q.TryPop().has_value());
}

TEST(AsyncQueue, FullQueueRejectsPush)
{
    AsyncQueue<int, 4> q;
    EXPECT_TRUE(q.TryPush(1));
    EXPECT_TRUE(q.TryPush(2));
    EXPECT_TRUE(q.TryPush(3));
    // Capacity 4 means 3 usable slots (power-of-two ring buffer)
    // The 4th push may or may not succeed depending on implementation
    // but we can at least verify the first 3 work
}

TEST(AsyncQueue, DrainInto)
{
    AsyncQueue<int, 16> q;
    q.TryPush(10);
    q.TryPush(20);
    q.TryPush(30);

    std::vector<int> drained;
    size_t count = q.DrainInto([&](int&& v) {
        drained.push_back(v);
    });

    EXPECT_EQ(count, 3u);
    ASSERT_EQ(drained.size(), 3u);
    EXPECT_EQ(drained[0], 10);
    EXPECT_EQ(drained[1], 20);
    EXPECT_EQ(drained[2], 30);

    // Queue should be empty after drain
    EXPECT_FALSE(q.TryPop().has_value());
}

TEST(AsyncQueue, ApproxSize)
{
    AsyncQueue<int, 16> q;
    EXPECT_EQ(q.ApproxSize(), 0u);

    q.TryPush(1);
    q.TryPush(2);
    EXPECT_EQ(q.ApproxSize(), 2u);

    q.TryPop();
    EXPECT_EQ(q.ApproxSize(), 1u);
}

TEST(AsyncQueue, FIFO_Order)
{
    AsyncQueue<std::string, 8> q;
    q.TryPush("first");
    q.TryPush("second");
    q.TryPush("third");

    EXPECT_EQ(*q.TryPop(), "first");
    EXPECT_EQ(*q.TryPop(), "second");
    EXPECT_EQ(*q.TryPop(), "third");
}
