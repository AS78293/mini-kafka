#include "protocol/request_handler.h"

#include <algorithm>
#include <vector>

namespace mk {

namespace {

void checkTopicName(std::string_view name) {
  if (!validTopicName(name)) {
    throw RequestError{Status::kBadRequest, "bad topic name"};
  }
}

class ProduceHandler : public RequestHandler {
 public:
  explicit ProduceHandler(TopicManager& topics) : topics_{topics} {}

 private:
  void decode(ByteReader& body) override {
    topic_ = body.getString();
    key_ = body.getBytes();
    value_ = body.getBytes();
  }

  void execute(ByteWriter& response) override {
    // Both checks come first, so a refused request never creates a topic.
    checkTopicName(topic_);
    if (key_.size() + value_.size() > kMaxKeyValueSize) {
      throw RequestError{Status::kTooLarge, "key plus value is over 1 MiB"};
    }

    Topic& topic = topics_.findOrCreate(std::string{topic_});
    const std::uint32_t partition = topic.choosePartition(key_);
    const std::uint64_t offset = topic.partition(partition).append(key_, value_);
    response.putU32(partition);
    response.putU64(offset);
  }

  TopicManager& topics_;
  std::string_view topic_, key_, value_;  // views into the request
};

class FetchHandler : public RequestHandler {
 public:
  explicit FetchHandler(TopicManager& topics) : topics_{topics} {}

 private:
  void decode(ByteReader& body) override {
    topic_ = body.getString();
    partition_ = body.getU32();
    offset_ = body.getU64();
    maxMessages_ = body.getU32();
    body.getU32();  // wait time, ignored until phase 7
  }

  void execute(ByteWriter& response) override {
    checkTopicName(topic_);
    if (maxMessages_ == 0) {
      throw RequestError{Status::kBadRequest, "max messages is 0"};
    }
    Topic* topic = topics_.find(topic_);
    if (topic == nullptr || partition_ >= topic->partitionCount()) {
      throw RequestError{Status::kUnknownTopicOrPartition,
                         "unknown topic or partition"};
    }
    const Partition& partition = topic->partition(partition_);
    const std::uint64_t end = partition.endOffset();
    if (offset_ > end) {
      throw RequestError{Status::kOffsetOutOfRange,
                         "offset is past the end offset"};
    }

    const std::uint64_t limit = std::min<std::uint64_t>(
        end - offset_, std::min(maxMessages_, kMaxFetchMessages));
    std::vector<Message> messages;
    std::size_t bytes = 0;
    for (std::uint64_t i = 0; i < limit; ++i) {
      Message message = partition.read(offset_ + i);
      bytes += message.key.size() + message.value.size();
      // Always send at least one, or a big message could never be read.
      if (bytes > kMaxFetchBytes && !messages.empty()) break;
      messages.push_back(std::move(message));
    }

    response.putU64(end);
    response.putU32(static_cast<std::uint32_t>(messages.size()));
    for (std::size_t i = 0; i < messages.size(); ++i) {
      response.putU64(offset_ + i);
      response.putBytes(messages[i].key);
      response.putBytes(messages[i].value);
    }
  }

  TopicManager& topics_;
  std::string_view topic_;
  std::uint32_t partition_ = 0;
  std::uint64_t offset_ = 0;
  std::uint32_t maxMessages_ = 0;
};

}  // namespace

void RequestHandler::handle(ByteReader& body, ByteWriter& response) {
  // A DecodeError here is the client's fault. One thrown by execute would
  // mean damaged data on disk, so only decode is translated.
  try {
    decode(body);
  } catch (const DecodeError& e) {
    throw RequestError{Status::kBadRequest, e.what()};
  }
  if (body.remaining() != 0) {
    throw RequestError{Status::kBadRequest, "extra bytes after the request"};
  }
  execute(response);
}

std::unique_ptr<RequestHandler> makeHandler(std::uint8_t type,
                                            TopicManager& topics) {
  switch (static_cast<RequestType>(type)) {
    case RequestType::kProduce:
      return std::make_unique<ProduceHandler>(topics);
    case RequestType::kFetch:
      return std::make_unique<FetchHandler>(topics);
    default:
      return nullptr;
  }
}

std::string errorResponse(Status status, std::string_view message) {
  ByteWriter response;
  response.putU8(static_cast<std::uint8_t>(status));
  response.putString(message.substr(0, 1000));
  return response.data();
}

std::string handleRequest(std::string_view request, TopicManager& topics) {
  try {
    ByteReader reader{request};
    if (reader.remaining() == 0) {
      return errorResponse(Status::kBadRequest, "empty request");
    }
    const auto handler = makeHandler(reader.getU8(), topics);
    if (!handler) {
      return errorResponse(Status::kUnknownType, "unknown request type");
    }
    ByteWriter response;
    response.putU8(static_cast<std::uint8_t>(Status::kOk));
    handler->handle(reader, response);
    return response.data();
  } catch (const RequestError& e) {
    return errorResponse(e.status(), e.what());
  } catch (const std::exception& e) {  // for example, the disk is full
    return errorResponse(Status::kInternalError, e.what());
  }
}

}  // namespace mk
