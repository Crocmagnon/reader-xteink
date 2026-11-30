add_executable(ReaderHubTest
  ReaderHubTest.cpp
  ${REPO_ROOT}/lib/ReaderHub/Position.cpp
  ${REPO_ROOT}/lib/ReaderHub/WireJson.cpp
)

target_include_directories(ReaderHubTest PRIVATE ${REPO_ROOT}/lib/ReaderHub)

target_link_libraries(ReaderHubTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ReaderHubTest)
