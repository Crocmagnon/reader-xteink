# ArduinoJson 7.4.2 as pinned in platformio.ini, headers only.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)

add_executable(HubAnnotationsTest
  AnnotationsTest.cpp
  ${REPO_ROOT}/src/readerhub/Annotations.cpp
  ${REPO_ROOT}/src/ClippingStore.cpp
  ${REPO_ROOT}/src/util/BookCacheUtils.cpp
  ${REPO_ROOT}/src/util/BookmarkFile.cpp
  ${REPO_ROOT}/src/util/BookmarkUtil.cpp
  ${REPO_ROOT}/lib/Utf8/Utf8.cpp
)
target_link_libraries(HubAnnotationsTest PRIVATE crosspoint_test_common GTest::gtest_main)
target_include_directories(HubAnnotationsTest PRIVATE
  stubs
  ../clipping_store/stubs
  ../library_builder/stubs
  ${REPO_ROOT}/src
  ${REPO_ROOT}/lib/Serialization
  ${REPO_ROOT}/lib/Utf8
)
target_include_directories(HubAnnotationsTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
gtest_discover_tests(HubAnnotationsTest)
