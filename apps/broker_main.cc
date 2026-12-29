#include <unistd.h>

#include <exception>
#include <iostream>

#include "args.h"
#include "broker/offset_store.h"
#include "broker/topic_manager.h"
#include "net/server.h"

int main(int argc, char** argv) {
  try {
    const Args args{argc, argv, {"--port", "--data", "--partitions"}};
    const auto port = args.number("--port", 9000, 65535);
    const auto partitions = args.number("--partitions", 3, 1000);
    const std::string data = args.get("--data").value_or("./data");

    mk::TopicManager topics{data, partitions};
    mk::OffsetStore offsets{data};
    const mk::Server server{topics, offsets, static_cast<std::uint16_t>(port)};
    std::cout << "listening on 127.0.0.1:" << server.port() << std::endl;

    // The server has its own threads. Ctrl-C ends the process, and recovery
    // copes with a sudden stop.
    while (true) ::pause();
  } catch (const std::exception& e) {
    std::cerr << "mk-broker: " << e.what() << '\n';
    return 1;
  }
}
