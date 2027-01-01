add_executable(BookThemesTest
  BookThemesTest.cpp
  ${REPO_ROOT}/lib/BookThemes/BookThemes.cpp
)

target_include_directories(BookThemesTest PRIVATE
  ${REPO_ROOT}/lib/BookThemes
  ${REPO_ROOT}/lib/Fnv1a
)

target_link_libraries(BookThemesTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(BookThemesTest)
