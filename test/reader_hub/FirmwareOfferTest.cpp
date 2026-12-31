// The firmware offer of GET /api/v1/firmware/latest, the version rule and the digest check (OTA Task 6).
#include <gtest/gtest.h>

#include <cstring>
#include <string>

#include "FirmwareOffer.h"

using namespace readerhub;

namespace {

const std::string HEX = "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff";

std::string offerJson(const std::string& sha = HEX) {
  return R"({"version":"2026.12.2","board":"x4pro","size":5419296,"sha256":")" + sha + R"("})";
}

bool parse(const std::string& json, FirmwareOffer& out) { return parseFirmwareOffer(json.data(), json.size(), out); }

void digestOf(const std::string& hex, uint8_t (&sha)[32]) {
  for (size_t i = 0; i < 32; i++) sha[i] = uint8_t(std::stoi(hex.substr(2 * i, 2), nullptr, 16));
}

}  // namespace

TEST(FirmwareOfferTest, Parses) {
  FirmwareOffer o;
  ASSERT_TRUE(parse(offerJson(), o));
  EXPECT_EQ(o.version, "2026.12.2");
  EXPECT_EQ(o.board, "x4pro");
  EXPECT_EQ(o.size, 5419296u);
  EXPECT_EQ(o.sha256, HEX);
}

TEST(FirmwareOfferTest, RejectsBadDigestLength) {
  FirmwareOffer o;
  EXPECT_FALSE(parse(offerJson(HEX.substr(1)), o));
  EXPECT_FALSE(parse(offerJson(HEX + "0"), o));
  EXPECT_FALSE(parse(offerJson(HEX.substr(1) + "g"), o));
}

TEST(FirmwareOfferTest, RejectsMissingField) {
  FirmwareOffer o;
  EXPECT_FALSE(parse(R"({"version":"2026.12.2","board":"x4pro","sha256":")" + HEX + R"("})", o));
  EXPECT_FALSE(parse(R"({"version":"2026.12.2","size":5,"sha256":")" + HEX + R"("})", o));
  EXPECT_FALSE(parse(R"({"board":"x4pro","size":5,"sha256":")" + HEX + R"("})", o));
  EXPECT_FALSE(parse(R"({"version":"2026.12.2","board":"x4pro","size":5})", o));
  EXPECT_FALSE(parse(offerJson().substr(0, 40), o));  // truncated
}

TEST(FirmwareOfferTest, Newer) {
  EXPECT_TRUE(isNewerVersion("2026.12.2", "2026.12.1"));
  EXPECT_TRUE(isNewerVersion("2026.12.1", "2.1.0"));
  EXPECT_TRUE(isNewerVersion("2026.12.1", "2026.12.1-rc"));
}

TEST(FirmwareOfferTest, NotNewer) {
  EXPECT_FALSE(isNewerVersion("2026.12.1", "2026.12.1"));
  EXPECT_FALSE(isNewerVersion("2026.12.1", "2099.1.1"));
}

TEST(FirmwareOfferTest, UnparsableCurrent) { EXPECT_TRUE(isNewerVersion("2026.12.1", "dev-simulator")); }

TEST(FirmwareOfferTest, UnparsableLatest) { EXPECT_FALSE(isNewerVersion("garbage", "2026.12.1")); }

TEST(FirmwareOfferTest, DigestMatches) {
  uint8_t sha[32];
  digestOf(HEX, sha);
  EXPECT_TRUE(digestMatches(sha, HEX));
}

TEST(FirmwareOfferTest, DigestMismatch) {
  uint8_t sha[32];
  digestOf(HEX, sha);
  sha[31] ^= 1;
  EXPECT_FALSE(digestMatches(sha, HEX));
  EXPECT_FALSE(digestMatches(sha, HEX.substr(2)));
}

namespace {
constexpr int64_t CHECKED = 1800000000;
}

TEST(FirmwareCheckTest, OnceADayAndAfterAClockSetBack) {
  using readerhub::FirmwareCheck;
  EXPECT_TRUE(readerhub::firmwareCheckDue(FirmwareCheck{}, CHECKED));
  const FirmwareCheck check{CHECKED, "", ""};
  EXPECT_FALSE(readerhub::firmwareCheckDue(check, CHECKED));
  EXPECT_FALSE(readerhub::firmwareCheckDue(check, CHECKED + readerhub::FIRMWARE_CHECK_INTERVAL_S - 1));
  EXPECT_TRUE(readerhub::firmwareCheckDue(check, CHECKED + readerhub::FIRMWARE_CHECK_INTERVAL_S));
  EXPECT_TRUE(readerhub::firmwareCheckDue(check, CHECKED - 1));
}

TEST(FirmwareCheckTest, SurvivesItsFile) {
  const readerhub::FirmwareCheck written{CHECKED, "2.1.0", "2.0.0"};
  const auto read = readerhub::parseFirmwareCheck(readerhub::formatFirmwareCheck(written));
  EXPECT_EQ(read.checkedAt, CHECKED);
  EXPECT_EQ(read.latest, "2.1.0");
  EXPECT_EQ(read.installed, "2.0.0");
  for (const char* torn : {"", "1800000000", "1800000000\n2.1.0\n"}) {
    EXPECT_EQ(readerhub::parseFirmwareCheck(torn).checkedAt, 0) << torn;
  }
}

TEST(FirmwareCheckTest, AnnouncesANewerVersionUnlessRolledBack) {
  const auto announced = [](const char* latest, const char* installed, const char* current) {
    return readerhub::updateAnnounced({CHECKED, latest, installed}, current);
  };
  EXPECT_TRUE(announced("2.1.0", "", "2.0.0"));
  EXPECT_FALSE(announced("2.1.0", "", "2.1.0"));
  EXPECT_FALSE(announced("", "", "2.0.0"));
  EXPECT_FALSE(announced("2.1.0", "2.1.0", "2.0.0"));  // installed, then rolled back
  EXPECT_TRUE(announced("2.2.0", "2.1.0", "2.0.0"));
}
