#include <chrono>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

#include "args.h"
#include "client/client.h"

int main(int argc, char** argv) {
  try {
    const Args args{argc, argv, {"--port", "--topic", "--partition", "--group"}};
    const std::string topic = args.require("--topic");
    const std::string group = args.require("--group");
    args.require("--partition");
    const auto partition = args.number("--partition", 0);
    mk::Client client{
        static_cast<std::uint16_t>(args.number("--port", 9000, 65535))};

    std::uint64_t next = 0;
    while (true) {
      try {
        next = client.committedOffset(group, topic, partition);
        break;
      } catch (const mk::BrokerError& e) {
        if (e.status() != mk::Status::kUnknownTopicOrPartition) throw;
        std::cerr << "waiting for the topic to exist\n";
        std::this_thread::sleep_for(std::chrono::seconds{1});
      }
    }

    while (true) {
      const auto got = client.fetch(topic, partition, next,
                                    mk::kMaxFetchMessages, mk::kMaxFetchWaitMs);
      if (got.messages.empty()) continue;  // the wait ran out

      for (const auto& message : got.messages) {
        std::cout << message.offset << '\t' << message.key << '\t'
                  << message.value << '\n';
      }
      std::cout.flush();
      // Commit only what was really printed: at least once, never skipped.
      if (!std::cout) throw std::runtime_error("cannot write the output");
      next = got.messages.back().offset + 1;
      client.commit(group, topic, partition, next);
    }
  } catch (const std::exception& e) {
    std::cerr << "mk-consume: " << e.what() << '\n';
    return 1;
  }
}
