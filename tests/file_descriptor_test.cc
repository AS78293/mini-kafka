#include "common/file_descriptor.h"

#include <fcntl.h>
#include <gtest/gtest.h>

#include <type_traits>
#include <utility>

namespace {

static_assert(!std::is_copy_constructible_v<mk::FileDescriptor>);
static_assert(!std::is_copy_assignable_v<mk::FileDescriptor>);

int openNull() { return ::open("/dev/null", O_RDONLY); }
bool isOpen(int fd) { return ::fcntl(fd, F_GETFD) != -1; }

TEST(FileDescriptor, ClosesOnDestruction) {
  const int raw = openNull();
  { mk::FileDescriptor fd{raw}; }
  EXPECT_FALSE(isOpen(raw));
}

TEST(FileDescriptor, MoveConstructionEmptiesTheSource) {
  const int raw = openNull();
  {
    mk::FileDescriptor owner;
    {
      mk::FileDescriptor source{raw};
      mk::FileDescriptor moved{std::move(source)};
      EXPECT_FALSE(source.valid());
      EXPECT_EQ(moved.get(), raw);
      owner = std::move(moved);
      EXPECT_FALSE(moved.valid());
    }
    EXPECT_TRUE(isOpen(raw));  // the emptied objects closed nothing
  }
  EXPECT_FALSE(isOpen(raw));
}

TEST(FileDescriptor, MoveAssignmentClosesTheOldDescriptor) {
  const int first = openNull();
  const int second = openNull();
  mk::FileDescriptor a{first};
  mk::FileDescriptor b{second};
  a = std::move(b);
  EXPECT_FALSE(isOpen(first));
  EXPECT_EQ(a.get(), second);
  EXPECT_TRUE(isOpen(second));
}

}  // namespace
