#include <Epub/Epub/NoteMarkup.h>
#include <gtest/gtest.h>

namespace {
bool epubType(bool (*check)(const XML_Char**), const char* value) {
  const XML_Char* atts[] = {"epub:type", value, nullptr};
  return check(atts);
}
bool role(bool (*check)(const XML_Char**), const char* value) {
  const XML_Char* atts[] = {"role", value, nullptr};
  return check(atts);
}
}  // namespace

TEST(NoteMarkupTest, HasTokenMatchesWholeTokens) {
  EXPECT_TRUE(NoteMarkup::hasToken("footnote foo", "footnote"));
  EXPECT_TRUE(NoteMarkup::hasToken("foo  footnote", "footnote"));
  EXPECT_FALSE(NoteMarkup::hasToken("footnotes", "footnote"));
  EXPECT_FALSE(NoteMarkup::hasToken(nullptr, "x"));
}

TEST(NoteMarkupTest, IsNote) {
  EXPECT_TRUE(epubType(NoteMarkup::isNote, "endnote"));
  EXPECT_TRUE(epubType(NoteMarkup::isNote, "rearnote x"));
  EXPECT_TRUE(role(NoteMarkup::isNote, "doc-note"));
  EXPECT_FALSE(epubType(NoteMarkup::isNote, "noteref"));
  EXPECT_FALSE(NoteMarkup::isNote(nullptr));
}

TEST(NoteMarkupTest, IsHiddenFootnote) {
  EXPECT_TRUE(epubType(NoteMarkup::isHiddenFootnote, "footnotes"));
  EXPECT_TRUE(epubType(NoteMarkup::isHiddenFootnote, "footnote"));
  EXPECT_TRUE(role(NoteMarkup::isHiddenFootnote, "doc-footnote"));
  EXPECT_FALSE(epubType(NoteMarkup::isHiddenFootnote, "endnote"));
  EXPECT_FALSE(epubType(NoteMarkup::isHiddenFootnote, "note"));
}

TEST(NoteMarkupTest, IsNoteRef) {
  EXPECT_TRUE(epubType(NoteMarkup::isNoteRef, "noteref"));
  EXPECT_TRUE(role(NoteMarkup::isNoteRef, "doc-noteref"));
  EXPECT_FALSE(epubType(NoteMarkup::isNoteRef, "footnote"));
}

TEST(NoteMarkupTest, IsBacklink) {
  EXPECT_TRUE(role(NoteMarkup::isBacklink, "doc-backlink"));
  EXPECT_TRUE(epubType(NoteMarkup::isBacklink, "referrer"));
  EXPECT_FALSE(epubType(NoteMarkup::isBacklink, "noteref"));
}
