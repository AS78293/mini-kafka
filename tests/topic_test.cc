#include <gtest/gtest.h>

#include <filesystem>
#include <string>

#include "broker/topic_manager.h"
#include "temp_dir.h"

namespace {

namespace fs = std::filesystem;

TEST(TopicManager, HashMatchesTheDesign) {
  EXPECT_EQ(mk::fnv1a(""), 14695981039346656037ull);
  EXPECT_EQ(mk::fnv1a("a"), 0xaf63dc4c8601ec8cull);
  EXPECT_EQ(mk::fnv1a("customer-42") % 3, 2u);
  EXPECT_EQ(mk::fnv1a("customer-7") % 3, 0u);
}

TEST(TopicManager, ChecksNames) {
  for (const std::string name : {"a", "0", "orders", "a.b_c-d"}) {
    EXPECT_TRUE(mk::validTopicName(name)) << name;
  }
  EXPECT_TRUE(mk::validTopicName(std::string(100, 'a')));
  for (const std::string name : {"", ".", "..", "../x", "a/b", ".tmp-a", "-a",
                                 "_a", "Orders", "a b"}) {
    EXPECT_FALSE(mk::validTopicName(name)) << name;
  }
  EXPECT_FALSE(mk::validTopicName(std::string(101, 'a')));
  EXPECT_FALSE(mk::validTopicName(std::string("a\0b", 3)));
}

TEST(TopicManager, TakesTurnsWithoutAKey) {
  TempDir dir;
  mk::TopicManager topics{dir.path(), 3};
  mk::Topic& topic = topics.findOrCreate("orders");
  for (int i = 0; i < 9; ++i) {
    EXPECT_EQ(topic.choosePartition(""), static_cast<unsigned>(i % 3));
  }
}

TEST(TopicManager, LoadsTopicsAndKeepsTheirPartitionCount) {
  TempDir dir;
  {
    mk::TopicManager topics{dir.path(), 3};
    EXPECT_EQ(topics.find("orders"), nullptr);
    topics.findOrCreate("orders").partition(2).append("k", "v");
  }
  mk::TopicManager topics{dir.path(), 5};
  mk::Topic* orders = topics.find("orders");
  ASSERT_NE(orders, nullptr);
  EXPECT_EQ(orders->partitionCount(), 3u);
  EXPECT_EQ(orders->partition(2).read(0).value, "v");
  EXPECT_EQ(topics.findOrCreate("new").partitionCount(), 5u);
}

TEST(TopicManager, DeletesUnfinishedTopicsAtStartup) {
  TempDir dir;
  fs::create_directory(dir.path() / ".tmp-orders");
  mk::TopicManager topics{dir.path(), 3};
  EXPECT_FALSE(fs::exists(dir.path() / ".tmp-orders"));
  EXPECT_EQ(topics.find("orders"), nullptr);
}

TEST(TopicManager, RefusesATopicWithAMissingPartition) {
  TempDir dir;
  mk::TopicManager{dir.path(), 3}.findOrCreate("orders");
  fs::remove(dir.path() / "orders" / "1.log");
  EXPECT_THROW((mk::TopicManager{dir.path(), 3}), std::runtime_error);
}

}  // namespace
