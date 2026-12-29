#include <arpa/inet.h>
#include <gtest/gtest.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>

#include <chrono>
#include <string>
#include <system_error>
#include <thread>

#include "common/bytes.h"
#include "net/frame.h"
#include "net/socket.h"

namespace {

// Sends bytes as they are, with no frame length added.
void sendRaw(int fd, std::string_view data) {
  while (!data.empty()) {
    const ssize_t n = ::send(fd, data.data(), data.size(), 0);
    ASSERT_GT(n, 0);
    data.remove_prefix(static_cast<std::size_t>(n));
  }
}

std::string framed(std::string_view body) {
  mk::ByteWriter w;
  w.putBytes(body);
  return w.data();
}

// A connected pair of sockets on a port chosen by the system.
struct Connection {
  Connection() {
    mk::ignoreSigpipe();
    mk::Listener listener = mk::listenOnLoopback(0);
    client = mk::connectToLoopback(listener.port);
    server = mk::acceptClient(listener.socket.get());
  }
  mk::FileDescriptor client;
  mk::FileDescriptor server;
};

// Accepts one client and sends each of its frames straight back until it
// disconnects or breaks the protocol.
void echoOneClient(int listenFd) {
  const mk::FileDescriptor client = mk::acceptClient(listenFd);
  try {
    while (const auto frame = mk::readFrame(client.get())) {
      mk::writeFrame(client.get(), *frame);
    }
  } catch (const std::exception&) {
  }
}

// The echo server on its own thread, with a client connected to it.
class Echo : public ::testing::Test {
 protected:
  Echo() {
    mk::ignoreSigpipe();
    listener = mk::listenOnLoopback(0);
    thread = std::thread{[this] { echoOneClient(listener.socket.get()); }};
    client = mk::connectToLoopback(listener.port);
  }
  ~Echo() override {
    client = {};  // disconnecting ends the server's loop
    thread.join();
  }

  mk::Listener listener;
  std::thread thread;
  mk::FileDescriptor client;
};

TEST(Socket, ListensOnLoopbackAndReportsThePort) {
  const mk::Listener listener = mk::listenOnLoopback(0);
  EXPECT_NE(listener.port, 0);

  sockaddr_in address{};
  socklen_t size = sizeof address;
  ASSERT_EQ(::getsockname(listener.socket.get(),
                          reinterpret_cast<sockaddr*>(&address), &size),
            0);
  EXPECT_EQ(ntohl(address.sin_addr.s_addr), INADDR_LOOPBACK);
  EXPECT_EQ(ntohs(address.sin_port), listener.port);
}

TEST_F(Echo, LargeFrameComesBackIntact) {
  std::string body(1 << 20, '\0');
  for (std::size_t i = 0; i < body.size(); ++i) {
    body[i] = static_cast<char>(i % 251);
  }
  mk::writeFrame(client.get(), body);
  EXPECT_EQ(mk::readFrame(client.get()), body);
}

TEST_F(Echo, FrameSentOneByteAtATime) {
  const int yes = 1;
  ASSERT_EQ(::setsockopt(client.get(), IPPROTO_TCP, TCP_NODELAY, &yes,
                         sizeof yes),
            0);
  for (char c : framed("one byte at a time")) {
    sendRaw(client.get(), {&c, 1});
    std::this_thread::sleep_for(std::chrono::milliseconds(2));
  }
  EXPECT_EQ(mk::readFrame(client.get()), "one byte at a time");
}

TEST_F(Echo, TwoFramesInOneSend) {
  sendRaw(client.get(), framed("first") + framed("second"));
  EXPECT_EQ(mk::readFrame(client.get()), "first");
  EXPECT_EQ(mk::readFrame(client.get()), "second");
}

TEST_F(Echo, SurvivesADisconnectMidFrame) {
  sendRaw(client.get(), framed("never finished").substr(0, 9));
  // The fixture disconnects and joins; a hang or crash fails the test.
}

TEST(Frame, ReportsAClosedConnection) {
  const std::string frame = framed("hello");
  // 0 bytes is a clean close. Any other cut is inside a frame.
  for (std::size_t sent = 0; sent < frame.size(); ++sent) {
    SCOPED_TRACE(sent);
    Connection c;
    sendRaw(c.client.get(), frame.substr(0, sent));
    c.client = {};
    if (sent == 0) {
      EXPECT_EQ(mk::readFrame(c.server.get()), std::nullopt);
    } else {
      EXPECT_THROW(mk::readFrame(c.server.get()), mk::TruncatedFrame);
    }
  }
}

// Only the length is sent, so these pass only if it is rejected at once,
// without waiting for a body.
TEST(Frame, RejectsBadLengthsBeforeReadingTheBody) {
  for (std::uint32_t length :
       {0u, static_cast<std::uint32_t>(mk::kMaxFrameSize + 1), 0xFFFFFFFFu}) {
    SCOPED_TRACE(length);
    Connection c;
    mk::ByteWriter header;
    header.putU32(length);
    sendRaw(c.client.get(), header.data());
    EXPECT_THROW(mk::readFrame(c.server.get()), mk::BadFrameLength);
  }
}

TEST(Frame, RefusesToWriteABadLength) {
  Connection c;
  EXPECT_THROW(mk::writeFrame(c.client.get(), ""), mk::BadFrameLength);
  EXPECT_THROW(mk::writeFrame(c.client.get(),
                              std::string(mk::kMaxFrameSize + 1, 'x')),
               mk::BadFrameLength);
}

// Without ignoreSigpipe, this would kill the test program.
TEST(Frame, WritingToAClosedConnectionThrows) {
  Connection c;
  c.server = {};
  EXPECT_THROW(
      {
        for (int i = 0; i < 100; ++i) {
          mk::writeFrame(c.client.get(), std::string(1 << 16, 'x'));
        }
      },
      std::system_error);
}

}  // namespace
