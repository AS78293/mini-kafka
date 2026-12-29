#pragma once

#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

#include "broker/offset_store.h"
#include "broker/topic_manager.h"
#include "common/bytes.h"
#include "protocol/protocol.h"

namespace mk {

// A request that is refused, with the status to send back.
class RequestError : public std::runtime_error {
 public:
  RequestError(Status status, const std::string& message)
      : std::runtime_error{message}, status_{status} {}
  Status status() const { return status_; }

 private:
  Status status_;
};

// One subclass per request type.
class RequestHandler {
 public:
  virtual ~RequestHandler() = default;

  // Reads the body, then does the work and appends the reply to response.
  void handle(ByteReader& body, ByteWriter& response);

 private:
  // Only reads the fields: must not change anything.
  virtual void decode(ByteReader& body) = 0;
  // Runs only after the whole body has been read successfully.
  virtual void execute(ByteWriter& response) = 0;
};

// The factory. Returns nullptr for an unknown type.
std::unique_ptr<RequestHandler> makeHandler(std::uint8_t type,
                                            TopicManager& topics,
                                            OffsetStore& offsets);

// An error response: the status, then a string explaining it.
std::string errorResponse(Status status, std::string_view message);

// Turns one request frame into one response frame. Failures become error
// responses, so nothing a client sends can escape as an exception.
std::string handleRequest(std::string_view request, TopicManager& topics,
                          OffsetStore& offsets);

}  // namespace mk
