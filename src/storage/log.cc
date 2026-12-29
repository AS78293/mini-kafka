#include "storage/log.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <stdexcept>
#include <string>
#include <system_error>

namespace mk {

namespace {

[[noreturn]] void throwErrno(const std::string& what) {
  throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace

Log::Log(const std::filesystem::path& path)
    : file_{::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644)} {
  if (!file_.valid()) throwErrno("open " + path.string());

  struct stat info{};
  if (::fstat(file_.get(), &info) != 0) throwErrno("fstat " + path.string());
  if (info.st_size != 0) {
    // TODO(phase 3): scan the file and rebuild the index instead.
    throw std::runtime_error("cannot reopen a non-empty log yet: " +
                             path.string());
  }
}

std::uint64_t Log::append(std::string_view key, std::string_view value) {
  if (broken_) throw std::runtime_error("log is unusable after a failed write");

  // Throws if the message is too large, before the file is touched.
  const std::string encoded = encodeMessage(key, value);

  // Make room in the index now, so that nothing can fail after the write.
  if (index_.size() == index_.capacity()) {
    index_.reserve(std::max<std::size_t>(16, index_.capacity() * 2));
  }

  try {
    writeAllAt(file_.get(), encoded, size_);
  } catch (...) {
    // Part of the message may be in the file. Cut it off.
    if (::ftruncate(file_.get(), static_cast<off_t>(size_)) != 0) {
      broken_ = true;
    }
    throw;
  }

  index_.push_back(size_);
  size_ += encoded.size();
  return index_.size() - 1;
}

Message Log::read(std::uint64_t offset) const {
  if (offset >= endOffset()) throw std::out_of_range("offset past the end");

  const std::uint64_t start = index_[offset];
  const std::uint64_t end = offset + 1 < endOffset() ? index_[offset + 1] : size_;
  std::string encoded(end - start, '\0');
  readAllAt(file_.get(), encoded, start);
  return decodeMessage(encoded);
}

}  // namespace mk
