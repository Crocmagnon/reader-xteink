add_executable(NoteExtractorTest
  NoteExtractorTest.cpp
  ${REPO_ROOT}/lib/Epub/Epub/NoteExtractor.cpp
  ${REPO_ROOT}/lib/Epub/Epub/htmlEntities.cpp
)

target_include_directories(NoteExtractorTest PRIVATE
  ${REPO_ROOT}/test/chapter_html_slim_parser/stubs
  ${REPO_ROOT}/lib/Epub/Epub
)

target_link_libraries(NoteExtractorTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
  expat
)

gtest_discover_tests(NoteExtractorTest)
