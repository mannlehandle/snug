add_executable(BackTapTest BackTapTest.cpp ../../lib/hal/BackTapDetector.cpp)

target_include_directories(BackTapTest PRIVATE ../../lib/hal)

target_link_libraries(BackTapTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BackTapTest)
