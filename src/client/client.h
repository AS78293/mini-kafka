#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "common/file_descriptor.h"
#include "protocol/protocol.h"

namespace mk {

// The broker answered with an error status.
class BrokerError : public std::runtime_error {
 public:
  BrokerError(Status status, const std::string& message)
      : std::runtime_error{message}, status_{status} {}
  Status status() const { return status_; }

 private:
  Status status_;
};

struct ProduceResult {
  std::uint32_t partition;
  std::uint64_t offset;
};

struct FetchedMessage {
  std::uint64_t offset;
  std::string key;
  std::string value;
};

struct FetchResult {
  std::uint64_t endOffset;
  std::vector<FetchedMessage> messages;
};

// One connection to a broker on this machine.
class Client {
 public:
  explicit Client(std::uint16_t port);

  ProduceResult produce(std::string_view topic, std::string_view key,
                        std::string_view value);
  FetchResult fetch(std::string_view topic, std::uint32_t partition,
                    std::uint64_t offset,
                    std::uint32_t maxMessages = kMaxFetchMessages,
                    std::uint32_t waitMs = 0);
  // nextOffset is the next offset the group should read.
  void commit(std::string_view group, std::string_view topic,
              std::uint32_t partition, std::uint64_t nextOffset);
  // 0 if the group has never committed.
  std::uint64_t committedOffset(std::string_view group, std::string_view topic,
                                std::uint32_t partition);

 private:
  // Sends a request and returns the body of an OK response.
  std::string call(std::string_view request);

  FileDescriptor socket_;
};

}  // namespace mk
