#include <gtest/gtest.h>
#include <sys/socket.h>

#include <atomic>
#include <chrono>
#include <iostream>
#include <latch>
#include <memory>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "client/client.h"
#include "net/frame.h"
#include "net/socket.h"
#include "temp_dir.h"
#include "test_broker.h"

namespace {

using namespace std::chrono_literals;

// Runs work(0) to work(count-1), each on its own thread, and waits for them.
// An exception becomes a test failure instead of ending the program.
template <typename Work>
void inParallel(int count, Work work) {
  std::latch start{count};  // so that the threads really do overlap
  std::vector<std::thread> threads;
  for (int i = 0; i < count; ++i) {
    threads.emplace_back([&, i] {
      start.arrive_and_wait();
      try {
        work(i);
      } catch (const std::exception& e) {
        ADD_FAILURE() << "thread " << i << ": " << e.what();
      }
    });
  }
  for (auto& thread : threads) thread.join();
}

// R7
TEST(Concurrency, EightProducersLoseAndRepeatNothing) {
  constexpr int kProducers = 8;
  constexpr int kEach = 10'000;
  TempDir dir;
  TestBroker broker{dir.path(), 3};
  const std::uint16_t port = broker.server.port();

  const auto before = std::chrono::steady_clock::now();
  inParallel(kProducers, [&](int producer) {
    mk::Client client{port};
    for (int i = 0; i < kEach; ++i) {
      client.produce("orders", "",
                     std::to_string(producer) + ":" + std::to_string(i));
    }
  });

  const std::chrono::duration<double> seconds =
      std::chrono::steady_clock::now() - before;
  std::cout << "produced " << kProducers * kEach / seconds.count()
            << " messages per second\n";

  mk::Client client{port};
  std::set<std::string> seen;
  std::uint64_t total = 0;
  for (std::uint32_t partition = 0; partition < 3; ++partition) {
    std::uint64_t offset = 0;
    while (true) {
      const auto got = client.fetch("orders", partition, offset);
      if (got.messages.empty()) break;
      for (const auto& message : got.messages) {
        ASSERT_EQ(message.offset, offset++);
        ASSERT_TRUE(seen.insert(message.value).second) << message.value;
      }
    }
    total += offset;
  }
  EXPECT_EQ(total, static_cast<std::uint64_t>(kProducers * kEach));
  for (int producer = 0; producer < kProducers; ++producer) {
    for (int i = 0; i < kEach; ++i) {
      ASSERT_TRUE(seen.contains(std::to_string(producer) + ":" +
                                std::to_string(i)));
    }
  }
}

TEST(Concurrency, EightClientsCreateTheSameTopic) {
  TempDir dir;
  TestBroker broker{dir.path(), 3};
  const std::uint16_t port = broker.server.port();

  // Several rounds: one race is easy to get away with.
  for (int round = 0; round < 20; ++round) {
    const std::string topic = "topic-" + std::to_string(round);
    std::vector<mk::ProduceResult> results(8);
    inParallel(8, [&](int i) {
      mk::Client client{port};
      results[i] = client.produce(topic, "", "v");
    });

    std::set<std::pair<std::uint32_t, std::uint64_t>> places;
    for (const auto& r : results) places.insert({r.partition, r.offset});
    ASSERT_EQ(places.size(), 8u) << topic;

    mk::Client client{port};
    std::uint64_t total = 0;
    for (std::uint32_t p = 0; p < 3; ++p) {
      total += client.fetch(topic, p, 0).endOffset;
    }
    ASSERT_EQ(total, 8u) << topic;
  }
}

// R8, with a well-behaved client working at the same time.
TEST(Concurrency, BadInputDoesNotDisturbOtherClients) {
  TempDir dir;
  TestBroker broker{dir.path(), 1};
  const std::uint16_t port = broker.server.port();
  std::atomic<bool> finished{false};

  std::thread attacker{[&] {
    const std::string bad[] = {
        std::string("\x00\x00\x00\x01\x63", 5),  // unknown type
        std::string("\x00\x00\x00\x02\x01\x00", 6),  // cut-off body
        std::string("\xff\xff\xff\xff", 4),      // oversized frame
        std::string("\x00\x00\x00\x09\x01", 5),  // disconnect mid-frame
    };
    do {
      for (const auto& data : bad) {
        const mk::FileDescriptor socket = mk::connectToLoopback(port);
        ::send(socket.get(), data.data(), data.size(), 0);
      }
    } while (!finished);
  }};

  try {
    mk::Client client{port};
    for (std::uint64_t i = 0; i < 500; ++i) {
      EXPECT_EQ(client.produce("orders", "k", "v").offset, i);
    }
  } catch (const std::exception& e) {
    ADD_FAILURE() << e.what();
  }
  finished = true;
  attacker.join();
}

TEST(Concurrency, StopReturnsWhileClientsAreConnected) {
  TempDir dir;
  TestBroker broker{dir.path(), 3};
  const std::uint16_t port = broker.server.port();

  mk::Client idle{port};
  idle.produce("orders", "k", "v");
  const mk::FileDescriptor silent = mk::connectToLoopback(port);
  const mk::FileDescriptor midFrame = mk::connectToLoopback(port);
  ::send(midFrame.get(), "\x00\x00", 2, 0);
  while (broker.server.connectionCount() < 3) std::this_thread::sleep_for(1ms);

  const auto before = std::chrono::steady_clock::now();
  broker.server.stop();
  EXPECT_LT(std::chrono::steady_clock::now() - before, 2s);

  EXPECT_EQ(broker.server.connectionCount(), 0u);
  EXPECT_EQ(mk::readFrame(silent.get()), std::nullopt);
  EXPECT_THROW(idle.produce("orders", "k", "v"), std::exception);
  EXPECT_THROW(mk::connectToLoopback(port), std::exception);
  broker.server.stop();  // a second call does nothing
}

TEST(Concurrency, FinishedThreadsAreJoinedWhileRunning) {
  TempDir dir;
  TestBroker broker{dir.path(), 3};
  for (int i = 0; i < 50; ++i) {
    mk::Client{broker.server.port()}.produce("orders", "k", "v");
  }
  const auto deadline = std::chrono::steady_clock::now() + 5s;
  while (broker.server.connectionCount() > 0 &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(10ms);
  }
  EXPECT_EQ(broker.server.connectionCount(), 0u);
}

}  // namespace
