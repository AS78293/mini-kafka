cmake_minimum_required(VERSION 3.24)
project(mini_kafka LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Warnings apply to our targets only, not to GoogleTest.
add_library(mk_warnings INTERFACE)
target_compile_options(mk_warnings INTERFACE -Wall -Wextra -Wpedantic)

# Add each new .cc file under src/ to this list.
add_library(minikafka STATIC
  src/broker/offset_store.cc
  src/broker/topic_manager.cc
  src/client/client.cc
  src/common/bytes.cc
  src/common/crc32.cc
  src/common/file_descriptor.cc
  src/net/frame.cc
  src/net/server.cc
  src/net/socket.cc
  src/protocol/request_handler.cc
  src/storage/log.cc
  src/storage/message.cc
)
target_include_directories(minikafka PUBLIC src)
target_link_libraries(minikafka PRIVATE mk_warnings)

find_package(Threads REQUIRED)
target_link_libraries(minikafka PUBLIC Threads::Threads)

# The three commands, built as mk-broker, mk-produce and mk-consume.
foreach(command broker produce consume)
  add_executable(mk-${command} apps/${command}_main.cc)
  target_link_libraries(mk-${command} PRIVATE minikafka mk_warnings)
endforeach()

include(CTest)
if(BUILD_TESTING)
  include(FetchContent)
  FetchContent_Declare(googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.18.0
    GIT_SHALLOW TRUE
  )
  set(INSTALL_GTEST OFF)
  FetchContent_MakeAvailable(googletest)

  # Add each new test file to this list.
  add_executable(mk_tests
    tests/broker_test.cc
    tests/bytes_test.cc
    tests/concurrency_test.cc
    tests/file_descriptor_test.cc
    tests/log_test.cc
    tests/message_test.cc
    tests/net_test.cc
    tests/offset_test.cc
    tests/recovery_test.cc
    tests/topic_test.cc
    tests/waiting_test.cc
  )
  target_link_libraries(mk_tests PRIVATE minikafka mk_warnings GTest::gtest_main)

  include(GoogleTest)
  # The time limit turns a hung test into a failure.
  gtest_discover_tests(mk_tests PROPERTIES TIMEOUT 60)
endif()
