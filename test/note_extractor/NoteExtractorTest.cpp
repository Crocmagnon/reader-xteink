#include <HalStorage.h>
#include <expat.h>
#include <gtest/gtest.h>

#include <string>

#include "NoteExtractor.h"
#include "test/ScopedTempDir.h"

namespace {

class NoteExtractorTest : public ::testing::Test {
 protected:
  ScopedTempDir tempDir;

  std::string writeFile(const std::string& body) {
    const std::string path = (tempDir.path() / "chap.xhtml").string();
    const std::string xhtml =
        "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
        "<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">"
        "<body>" +
        body + "</body></html>";
    HalFile file;
    EXPECT_TRUE(file.open(path.c_str(), "wb"));
    EXPECT_EQ(file.write(xhtml.data(), xhtml.size()), xhtml.size());
    return path;
  }

  NoteExtractStatus extract(const std::string& body, const char* id, std::string& out,
                            size_t maxBytes = MAX_NOTE_BYTES) {
    return extractNote(writeFile(body), id, maxBytes, out);
  }
};

bool contains(const std::string& s, const std::string& needle) { return s.find(needle) != std::string::npos; }

const char* kTypicalNotes =
    "<p>Body text.</p>"
    "<section epub:type=\"footnotes\"><aside epub:type=\"footnote\" id=\"ntb-001\">"
    "<p>Lire <i>Chaos sous la montagne</i>. <a epub:type=\"referrer\" href=\"chap2.xhtml#ref1\">1</a></p>"
    "</aside></section>";

TEST_F(NoteExtractorTest, ExtractsAsideById) {
  std::string out;
  ASSERT_EQ(extract(kTypicalNotes, "ntb-001", out), NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Lire"));
  EXPECT_TRUE(contains(out, "<i>Chaos sous la montagne</i>"));
  EXPECT_TRUE(contains(out, "1"));
  EXPECT_FALSE(contains(out, "href=\"chap2.xhtml"));
  EXPECT_EQ(out.rfind("<html><body>", 0), 0u);
  EXPECT_TRUE(contains(out, "</body></html>"));
}

TEST_F(NoteExtractorTest, BacklinkDroppedTextKept) {
  std::string out;
  ASSERT_EQ(extract(kTypicalNotes, "ntb-001", out), NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "1</p>"));
  EXPECT_FALSE(contains(out, "<a "));
  EXPECT_FALSE(contains(out, "</a>"));
}

TEST_F(NoteExtractorTest, TargetInsideNoteYieldsWholeNote) {
  std::string out;
  ASSERT_EQ(extract("<aside epub:type=\"footnote\"><p id=\"inner\">A</p><p>B</p></aside>", "inner", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "A"));
  EXPECT_TRUE(contains(out, "B"));
}

TEST_F(NoteExtractorTest, RoleDocEndnoteRecognised) {
  std::string out;
  ASSERT_EQ(extract("<div role=\"doc-endnote\" id=\"e1\"><p>Text</p></div>", "e1", out), NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Text"));
}

TEST_F(NoteExtractorTest, TokenListRecognised) {
  std::string out;
  ASSERT_EQ(extract("<aside epub:type=\"footnote foo\" id=\"n\"><p>Text</p></aside>", "n", out), NoteExtractStatus::Ok);
}

TEST_F(NoteExtractorTest, EarlierNoteIsNotMistakenForTarget) {
  std::string out;
  ASSERT_EQ(extract("<aside epub:type=\"footnote\" id=\"a\"><p>First</p></aside>"
                    "<aside epub:type=\"footnote\" id=\"b\"><p>Second</p></aside>",
                    "b", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Second"));
  EXPECT_FALSE(contains(out, "First"));
}

TEST_F(NoteExtractorTest, OrdinaryTargetIsNotANote) {
  std::string out;
  ASSERT_EQ(extract("<h2 id=\"ch3\">Chapter</h2>", "ch3", out), NoteExtractStatus::NotANote);
  EXPECT_TRUE(out.empty());
}

TEST_F(NoteExtractorTest, MissingIdNotFound) {
  std::string out;
  EXPECT_EQ(extract(kTypicalNotes, "nope", out), NoteExtractStatus::IdNotFound);
}

TEST_F(NoteExtractorTest, MissingFileUnreadable) {
  std::string out;
  EXPECT_EQ(extractNote((tempDir.path() / "absent.xhtml").string(), "x", MAX_NOTE_BYTES, out),
            NoteExtractStatus::Unreadable);
}

TEST_F(NoteExtractorTest, OverCapTooLarge) {
  std::string out;
  const std::string body =
      "<aside epub:type=\"footnote\" id=\"big\"><p>" + std::string(20 * 1024, 'x') + "</p></aside>";
  out = "stale";
  EXPECT_EQ(extract(body, "big", out, MAX_NOTE_BYTES), NoteExtractStatus::TooLarge);
  EXPECT_TRUE(out.empty());
}

TEST_F(NoteExtractorTest, OverCapNoteWithoutTargetIsSkipped) {
  std::string out;
  const std::string body = "<aside epub:type=\"footnote\"><p>" + std::string(20 * 1024, 'x') +
                           "</p></aside><aside epub:type=\"footnote\" id=\"small\"><p>ok</p></aside>";
  EXPECT_EQ(extract(body, "small", out), NoteExtractStatus::Ok);
}

TEST_F(NoteExtractorTest, OutputIsOnlyTheWrappedNote) {
  std::string out;
  ASSERT_EQ(extract(kTypicalNotes, "ntb-001", out), NoteExtractStatus::Ok);
  EXPECT_LT(out.size(), 1024u);
  EXPECT_EQ(out.rfind("<html", 0), 0u);
  EXPECT_EQ(out.compare(out.size() - 14, 14, "</body></html>"), 0);
}

TEST_F(NoteExtractorTest, ZeroMaxBytesNoteIsTooLarge) {
  std::string out;
  EXPECT_EQ(extract(kTypicalNotes, "ntb-001", out, 0), NoteExtractStatus::TooLarge);
  EXPECT_TRUE(out.empty());
}

TEST_F(NoteExtractorTest, ZeroMaxBytesOrdinaryTargetIsNotANote) {
  std::string out;
  EXPECT_EQ(extract("<h2 id=\"ch3\">Chapter</h2>" + std::string(kTypicalNotes), "ch3", out, 0),
            NoteExtractStatus::NotANote);
}

TEST_F(NoteExtractorTest, ZeroMaxBytesMissingIdNotFound) {
  std::string out;
  EXPECT_EQ(extract(kTypicalNotes, "nope", out, 0), NoteExtractStatus::IdNotFound);
}

TEST_F(NoteExtractorTest, EscapesTextAndAttributes) {
  std::string out;
  ASSERT_EQ(extract("<aside epub:type=\"footnote\" id=\"n\" title=\"a &quot;q&quot; &amp; b\">"
                    "<p>a &amp; b &lt; c &gt; d é</p></aside>",
                    "n", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "a &amp; b &lt; c"));
  EXPECT_TRUE(contains(out, "é"));
  EXPECT_TRUE(contains(out, "&quot;q&quot;"));

  XML_Parser parser = XML_ParserCreate(nullptr);
  const XML_Status status = XML_Parse(parser, out.data(), static_cast<int>(out.size()), 1);
  XML_ParserFree(parser);
  EXPECT_EQ(status, XML_STATUS_OK) << out;
}

TEST_F(NoteExtractorTest, KeepsImageSource) {
  std::string out;
  ASSERT_EQ(extract("<aside epub:type=\"footnote\" id=\"n\"><img src=\"../img/a.jpg\" alt=\"x\"/></aside>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "src=\"../img/a.jpg\""));
}

TEST_F(NoteExtractorTest, SameFileTargetInsideSectionWorks) {
  std::string out;
  ASSERT_EQ(extract("<p id=\"ref\">x</p><aside epub:type=\"endnote\" id=\"fn1\"><p>Same file</p></aside>", "fn1", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Same file"));
}

TEST_F(NoteExtractorTest, HtmlEntitiesUnderXhtml11DoctypeAreExpanded) {
  const std::string path = (tempDir.path() / "doctype.xhtml").string();
  const std::string xhtml =
      "<?xml version=\"1.0\"?><!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.1//EN\" "
      "\"http://www.w3.org/TR/xhtml11/DTD/xhtml11.dtd\"><html xmlns=\"http://www.w3.org/1999/xhtml\" "
      "xmlns:epub=\"http://www.idpf.org/2007/ops\"><body><aside epub:type=\"footnote\" id=\"n\">"
      "<p>p.&nbsp;12 &mdash; x &bogus; y</p></aside></body></html>";
  {
    HalFile file;
    ASSERT_TRUE(file.open(path.c_str(), "wb"));
    ASSERT_EQ(file.write(xhtml.data(), xhtml.size()), xhtml.size());
  }
  std::string out;
  ASSERT_EQ(extractNote(path, "n", MAX_NOTE_BYTES, out), NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out,
                       "p.\xC2\xA0"
                       "12"));
  EXPECT_TRUE(contains(out, "\xE2\x80\x94"));
  EXPECT_TRUE(contains(out, "&amp;bogus;"));
}

TEST_F(NoteExtractorTest, NoteOwnMarkersDroppedOtherAttributesKept) {
  std::string out;
  ASSERT_EQ(
      extract("<aside epub:type=\"footnote\" role=\"doc-footnote\" id=\"n1\" class=\"c\"><p>T</p></aside>", "n1", out),
      NoteExtractStatus::Ok);
  EXPECT_FALSE(contains(out, "epub:type"));
  EXPECT_FALSE(contains(out, "role"));
  EXPECT_TRUE(contains(out, "id=\"n1\""));
  EXPECT_TRUE(contains(out, "class=\"c\""));
}

}  // namespace
