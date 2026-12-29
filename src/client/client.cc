#include "client/client.h"

#include "common/bytes.h"
#include "net/frame.h"
#include "net/socket.h"

namespace mk {

Client::Client(std::uint16_t port) : socket_{connectToLoopback(port)} {
  ignoreSigpipe();
}

std::string Client::call(std::string_view request) {
  writeFrame(socket_.get(), request);
  const auto response = readFrame(socket_.get());
  if (!response) throw std::runtime_error("the broker closed the connection");

  ByteReader reader{*response};
  const auto status = static_cast<Status>(reader.getU8());
  if (status != Status::kOk) {
    throw BrokerError{status, std::string{reader.getString()}};
  }
  return std::string{reader.getRaw(reader.remaining())};
}

ProduceResult Client::produce(std::string_view topic, std::string_view key,
                              std::string_view value) {
  ByteWriter request;
  request.putU8(static_cast<std::uint8_t>(RequestType::kProduce));
  request.putString(topic);
  request.putBytes(key);
  request.putBytes(value);

  const std::string body = call(request.data());
  ByteReader reader{body};
  ProduceResult result{};
  result.partition = reader.getU32();
  result.offset = reader.getU64();
  return result;
}

FetchResult Client::fetch(std::string_view topic, std::uint32_t partition,
                          std::uint64_t offset, std::uint32_t maxMessages,
                          std::uint32_t waitMs) {
  ByteWriter request;
  request.putU8(static_cast<std::uint8_t>(RequestType::kFetch));
  request.putString(topic);
  request.putU32(partition);
  request.putU64(offset);
  request.putU32(maxMessages);
  request.putU32(waitMs);

  const std::string body = call(request.data());
  ByteReader reader{body};
  FetchResult result{};
  result.endOffset = reader.getU64();
  const std::uint32_t count = reader.getU32();
  for (std::uint32_t i = 0; i < count; ++i) {
    FetchedMessage message;
    message.offset = reader.getU64();
    message.key = reader.getBytes();
    message.value = reader.getBytes();
    result.messages.push_back(std::move(message));
  }
  return result;
}

void Client::commit(std::string_view group, std::string_view topic,
                    std::uint32_t partition, std::uint64_t nextOffset) {
  ByteWriter request;
  request.putU8(static_cast<std::uint8_t>(RequestType::kCommit));
  request.putString(group);
  request.putString(topic);
  request.putU32(partition);
  request.putU64(nextOffset);
  call(request.data());
}

std::uint64_t Client::committedOffset(std::string_view group,
                                      std::string_view topic,
                                      std::uint32_t partition) {
  ByteWriter request;
  request.putU8(static_cast<std::uint8_t>(RequestType::kGetOffset));
  request.putString(group);
  request.putString(topic);
  request.putU32(partition);
  const std::string body = call(request.data());
  return ByteReader{body}.getU64();
}

}  // namespace mk
