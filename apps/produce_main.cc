#include <exception>
#include <iostream>
#include <string>

#include "args.h"
#include "client/client.h"

namespace {

// std::endl flushes, so an acknowledged message is reported at once.
void report(const mk::ProduceResult& sent) {
  std::cout << "partition " << sent.partition << " offset " << sent.offset
            << std::endl;
}

}  // namespace

int main(int argc, char** argv) {
  try {
    const Args args{
        argc, argv, {"--port", "--topic", "--key", "--value"}, {"--stdin"}};
    const std::string topic = args.require("--topic");
    const bool fromStdin = args.get("--stdin").has_value();
    if (fromStdin ? args.get("--value") || args.get("--key")
                  : !args.get("--value")) {
      throw std::invalid_argument("use --value (with optional --key) or --stdin");
    }
    mk::Client client{
        static_cast<std::uint16_t>(args.number("--port", 9000, 65535))};

    if (fromStdin) {
      std::string line;
      while (std::getline(std::cin, line)) {
        report(client.produce(topic, "", line));
      }
    } else {
      report(client.produce(topic, args.get("--key").value_or(""),
                            args.require("--value")));
    }
  } catch (const std::exception& e) {
    std::cerr << "mk-produce: " << e.what() << '\n';
    return 1;
  }
}
