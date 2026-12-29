#include <gtest/gtest.h>

int placeholder();

// Proves that GoogleTest works and that tests link against the library.
TEST(Smoke, LinksAgainstLibrary) { EXPECT_EQ(placeholder(), 0); }
