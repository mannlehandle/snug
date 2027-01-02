add_executable(HeadlineWordsTest HeadlineWordsTest.cpp ../../src/util/HeadlineWords.cpp ../../lib/Utf8/Utf8.cpp)

target_include_directories(HeadlineWordsTest PRIVATE ../../src ../../lib/Utf8)

target_link_libraries(HeadlineWordsTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(HeadlineWordsTest)
