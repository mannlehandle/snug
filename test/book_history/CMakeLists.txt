add_executable(BookHistoryTest
  BookHistoryTest.cpp
  ${REPO_ROOT}/src/util/BookHistory.cpp
)

target_include_directories(BookHistoryTest PRIVATE
  ${REPO_ROOT}/src
)

target_link_libraries(BookHistoryTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BookHistoryTest)
