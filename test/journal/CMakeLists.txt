add_executable(JournalTest
  JournalTest.cpp
  ${REPO_ROOT}/src/ClippingStore.cpp
  ${REPO_ROOT}/src/journal/HighlightIndex.cpp
  ${REPO_ROOT}/src/journal/ReadingDiary.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
target_link_libraries(JournalTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(JournalTest PRIVATE
  ../clipping_store/stubs
  ../library_builder/stubs
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/lib/Utf8
)
gtest_discover_tests(JournalTest)
