#include <gtest/gtest.h>

#include "Place.h"

using readerhub::placeText;

namespace {
constexpr char PAGE[] = "page %d/%d";
}

TEST(PlaceText, ChapterPageAndPercent) {
  EXPECT_EQ(placeText("Les Trois", PAGE, 12, 40, 31), "Les Trois, page 12/40 (31 %)");
}

TEST(PlaceText, NoPageWhenTheChapterIsNotLaidOut) {
  EXPECT_EQ(placeText("Les Trois", PAGE, 0, 0, 31), "Les Trois (31 %)");
}

TEST(PlaceText, NoChapterWhenUnknown) {
  EXPECT_EQ(placeText("", PAGE, 12, 40, 31), "page 12/40 (31 %)");
  EXPECT_EQ(placeText("", PAGE, 0, 0, 31), "31 %");
}
