add_executable(ReadingPaceTest
  ReadingPaceTest.cpp
  ${REPO_ROOT}/src/activities/reader/ReadingPace.cpp
)

target_include_directories(ReadingPaceTest PRIVATE
  ${REPO_ROOT}/src/activities/reader
)

target_link_libraries(ReadingPaceTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ReadingPaceTest)
