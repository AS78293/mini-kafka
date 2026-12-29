#include "broker/offset_store.h"

#include <stdexcept>

#include "common/bytes.h"

namespace mk {

namespace {

// Log needs the folder to exist.
std::filesystem::path offsetsFile(const std::filesystem::path& dataDir) {
  std::filesystem::create_directories(dataDir);
  return dataDir / "__offsets.log";  // no topic name can start with _
}

}  // namespace

OffsetStore::OffsetStore(const std::filesystem::path& dataDir)
    : log_{offsetsFile(dataDir)} {
  for (std::uint64_t i = 0; i < log_.endOffset(); ++i) {
    const Message record = log_.read(i);
    ByteReader key{record.key};
    const std::string group{key.getString()};
    const std::string topic{key.getString()};
    const std::uint32_t partition = key.getU32();
    ByteReader value{record.value};
    const std::uint64_t next = value.getU64();
    if (key.remaining() != 0 || value.remaining() != 0) {
      throw std::runtime_error("bad record in __offsets.log");
    }
    offsets_[{group, topic, partition}] = next;
  }
}

void OffsetStore::commit(std::string_view group, std::string_view topic,
                         std::uint32_t partition, std::uint64_t nextOffset) {
  ByteWriter key;
  key.putString(group);
  key.putString(topic);
  key.putU32(partition);
  ByteWriter value;
  value.putU64(nextOffset);

  const std::lock_guard lock{mutex_};
  // The log first: if it throws, the map still matches the file.
  log_.append(key.data(), value.data());
  offsets_[{std::string{group}, std::string{topic}, partition}] = nextOffset;
}

std::uint64_t OffsetStore::committed(std::string_view group,
                                     std::string_view topic,
                                     std::uint32_t partition) const {
  const std::lock_guard lock{mutex_};
  const auto it =
      offsets_.find({std::string{group}, std::string{topic}, partition});
  return it == offsets_.end() ? 0 : it->second;
}

}  // namespace mk
