# ArduinoJson 7.4.2 as pinned in platformio.ini, headers only.
FetchContent_Declare(arduinojson GIT_REPOSITORY https://github.com/bblanchon/ArduinoJson.git GIT_TAG v7.4.2
                     SOURCE_SUBDIR no-build)
FetchContent_MakeAvailable(arduinojson)

add_executable(ReaderHubTest
  ReaderHubTest.cpp
  ReaderHubClientTest.cpp
  MemoryTest.cpp
  PersistenceTest.cpp
  FirmwareOfferTest.cpp
  SyncLogTest.cpp
  ScreensTest.cpp
  PlaceTest.cpp
  ViewTest.cpp
  WifiPolicyTest.cpp
  DictionaryChoiceTest.cpp
  SharedCasesTest.cpp
  ${REPO_ROOT}/lib/ReaderHub/ReaderHubClient.cpp
  ${REPO_ROOT}/lib/ReaderHub/DictionaryChoice.cpp
  ${REPO_ROOT}/lib/ReaderHub/FirmwareOffer.cpp
  ${REPO_ROOT}/lib/ReaderHub/ManifestReader.cpp
  ${REPO_ROOT}/lib/ReaderHub/Persistence.cpp
  ${REPO_ROOT}/lib/ReaderHub/Place.cpp
  ${REPO_ROOT}/lib/ReaderHub/Position.cpp
  ${REPO_ROOT}/lib/ReaderHub/Screens.cpp
  ${REPO_ROOT}/lib/ReaderHub/View.cpp
  ${REPO_ROOT}/lib/ReaderHub/SyncLog.cpp
  ${REPO_ROOT}/lib/ReaderHub/WifiPolicy.cpp
  ${REPO_ROOT}/lib/ReaderHub/WireJson.cpp
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/src/StreamingJsonParser.cpp
)

target_include_directories(ReaderHubTest PRIVATE
  ${REPO_ROOT}/lib/ReaderHub
  ${CMAKE_CURRENT_SOURCE_DIR}/stubs  # no-op Logging.h (the real one needs Arduino)
  ${REPO_ROOT}/freeink-sdk/libs/network/JsonSax/include
)
target_include_directories(ReaderHubTest SYSTEM PRIVATE ${arduinojson_SOURCE_DIR}/src)
target_compile_definitions(ReaderHubTest PRIVATE READER_HUB_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

target_link_libraries(ReaderHubTest PRIVATE
  crosspoint_test_common
  GTest::gtest_main
)

gtest_discover_tests(ReaderHubTest)
