#pragma once

#include <cstdint>
#include <filesystem>

#include "broker/offset_store.h"
#include "broker/topic_manager.h"
#include "net/server.h"

// A whole broker inside the test program.
struct TestBroker {
  TestBroker(const std::filesystem::path& data, std::uint32_t partitions)
      : topics{data, partitions}, offsets{data}, server{topics, offsets, 0} {}

  mk::TopicManager topics;
  mk::OffsetStore offsets;
  mk::Server server;  // destroyed first, which stops it
};
