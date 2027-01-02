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

  std::string backHref;

  NoteExtractStatus extract(const std::string& body, const char* id, std::string& out,
                            size_t maxBytes = MAX_NOTE_BYTES) {
    return extractNote(writeFile(body), id, maxBytes, out, backHref);
  }

  bool numberedCall(const std::string& body, const char* anchorId = "ap", const char* href = "chap.xhtml#n") {
    return isNumberedCall(writeFile(body), anchorId, href);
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
  EXPECT_EQ(extractNote((tempDir.path() / "absent.xhtml").string(), "x", MAX_NOTE_BYTES, out, backHref),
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
  ASSERT_EQ(extractNote(path, "n", MAX_NOTE_BYTES, out, backHref), NoteExtractStatus::Ok);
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

// Notes without markup: the target's block begins with a link back to the call.
const char* kBack = "<a href=\"chap.xhtml#ap\">1</a>";

std::string noteDiv(const std::string& inner) { return "<div class=\"ntb\" id=\"n\">" + inner + "</div>"; }

TEST_F(NoteExtractorTest, UntaggedTargetOnBlock) {
  std::string out;
  ASSERT_EQ(extract(noteDiv(std::string("<p>") + kBack + "- Note text</p>"), "n", out), NoteExtractStatus::Ok);
  EXPECT_EQ(backHref, "chap.xhtml#ap");
  EXPECT_EQ(out, "<html><body><div class=\"ntb\" id=\"n\"><p>1- Note text</p></div></body></html>");
}

TEST_F(NoteExtractorTest, UntaggedTargetOnTheBackLinkItself) {
  std::string out;
  ASSERT_EQ(extract("<p>Before</p><p><a id=\"n\" href=\"#ap\">1</a> Note text</p><p>After</p>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_EQ(backHref, "#ap");
  EXPECT_EQ(out, "<html><body><p>1 Note text</p></body></html>");
}

TEST_F(NoteExtractorTest, UntaggedLeadingWhitespaceAndWrappersAllowed) {
  std::string out;
  ASSERT_EQ(extract(noteDiv(std::string("\n  <p>&#160;<span><sup>") + kBack + "</sup></span> Text</p>\n"), "n", out),
            NoteExtractStatus::Ok);
}

TEST_F(NoteExtractorTest, UntaggedIdBeforeTheNestedBlock) {
  std::string out;
  ASSERT_EQ(extract("<div><span id=\"n\"></span><p>" + std::string(kBack) + " One</p><p>Two</p></div>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Two"));
}

TEST_F(NoteExtractorTest, UntaggedInnerBlockIsTheTargetBlock) {
  std::string out;
  ASSERT_EQ(extract("<div><div><p id=\"n\">" + std::string(kBack) + " Mine</p><p>Other</p></div></div>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(contains(out, "Mine"));
  EXPECT_FALSE(contains(out, "Other"));
}

TEST_F(NoteExtractorTest, UntaggedEarlierLinkParagraphNotMistaken) {
  std::string out;
  ASSERT_EQ(extract("<p><a href=\"x.xhtml#y\">See</a> also</p>" + noteDiv(std::string("<p>") + kBack + " Mine</p>"),
                    "n", out),
            NoteExtractStatus::Ok);
  EXPECT_FALSE(contains(out, "also"));
  EXPECT_EQ(backHref, "chap.xhtml#ap");
}

TEST_F(NoteExtractorTest, UntaggedEntityAndNonAsciiLettersCount) {
  std::string out;
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " \xC3\xA9</p>"), "n", out), NoteExtractStatus::Ok);
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " \xD0\x94</p>"), "n", out), NoteExtractStatus::Ok);
}

TEST_F(NoteExtractorTest, UntaggedNeedsTheLinkFirst) {
  std::string out;
  EXPECT_EQ(extract(noteDiv(std::string("<p>Text ") + kBack + "</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv(std::string("<p>[") + kBack + "] text</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv(std::string("<p><img src=\"a.jpg\"/>") + kBack + " text</p>"), "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_EQ(extract("<div><p>" + std::string(kBack) + " one</p><p id=\"n\">two</p></div>", "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_TRUE(out.empty());
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, UntaggedNeedsABackLink) {
  std::string out;
  EXPECT_EQ(extract(noteDiv("<p>Note text</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv("<p><a>1</a> Note text</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv(""), "n", out), NoteExtractStatus::NotANote);
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, UntaggedRejectsHeadings) {
  std::string out;
  EXPECT_EQ(extract("<h2 id=\"n\">" + std::string(kBack) + " Chapter</h2>", "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract("<h2><a id=\"n\" href=\"#ap\">1</a> Chapter</h2>", "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " text</p><h3>Title</h3>"), "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_EQ(extract("<div><h3>Title</h3><span id=\"n\"></span></div>", "n", out), NoteExtractStatus::NotANote);
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, UntaggedNeedsTextOutsideTheLink) {
  std::string out;
  EXPECT_EQ(extract("<dl><dt id=\"n\">" + std::string(kBack) + "</dt><dd>text</dd></dl>", "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv("<p><a href=\"#ap\">See</a> 12.</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, UntaggedBackLinkMustHaveNoLetter) {
  std::string out;
  EXPECT_EQ(extract("<div id=\"n\"><p><a href=\"a.html#r1\">Chapitre 1</a></p><p>Texte.</p></div>", "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_EQ(extract("<p id=\"n\"><a href=\"a.html#r1\">1. Dupont, <i>Histoire</i></a>, p. 12.</p>", "n", out),
            NoteExtractStatus::NotANote);
  EXPECT_TRUE(backHref.empty());
  for (const char* back : {"1", "[1]", "*", "\xE2\x86\xA9"}) {
    EXPECT_EQ(extract(noteDiv("<p><a href=\"#ap\">" + std::string(back) + "</a> Text</p>"), "n", out),
              NoteExtractStatus::Ok)
        << back;
  }
}

TEST_F(NoteExtractorTest, UntaggedNoteMayBeDigitsOnly) {
  std::string out;
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " 1984.</p>"), "n", out), NoteExtractStatus::Ok);
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " ...</p>"), "n", out), NoteExtractStatus::NotANote);
}

TEST_F(NoteExtractorTest, UntaggedTargetStillJumpsWhenTheRestCannotBeParsed) {
  std::string out;
  EXPECT_EQ(extract("<section id=\"n\">\n<p><br></p></section>", "n", out), NoteExtractStatus::NotANote);
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " Te<br>xt</p>"), "n", out), NoteExtractStatus::NotANote);
  EXPECT_TRUE(out.empty());
  EXPECT_TRUE(backHref.empty());
  EXPECT_EQ(extract("<aside epub:type=\"footnote\" id=\"n\"><p>Te<br>xt</p></aside>", "n", out),
            NoteExtractStatus::Unreadable);
}

TEST_F(NoteExtractorTest, UntaggedBodyIsNotATargetBlock) {
  std::string out;
  EXPECT_EQ(extract("<a id=\"n\" href=\"#ap\">1</a> Text", "n", out), NoteExtractStatus::NotANote);
}

TEST_F(NoteExtractorTest, TaggedNoteHasNoBackHref) {
  std::string out;
  backHref = "stale";
  ASSERT_EQ(extract(kTypicalNotes, "ntb-001", out), NoteExtractStatus::Ok);
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, TaggedNoteReplacesAnUntaggedCandidate) {
  std::string out;
  ASSERT_EQ(extract("<div><aside epub:type=\"footnote\" id=\"n\"><p>Tagged</p></aside></div>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_TRUE(backHref.empty());
  EXPECT_EQ(out, "<html><body><aside id=\"n\"><p>Tagged</p></aside></body></html>");
}

TEST_F(NoteExtractorTest, UntaggedContainerMarkersDropped) {
  std::string out;
  ASSERT_EQ(extract("<div epub:type=\"footnotes\" id=\"n\">" + std::string(kBack) + " text</div>", "n", out),
            NoteExtractStatus::Ok);
  EXPECT_FALSE(contains(out, "epub:type"));
}

TEST_F(NoteExtractorTest, UntaggedZeroMaxBytes) {
  std::string out;
  EXPECT_EQ(extract(noteDiv(std::string("<p>") + kBack + " text</p>"), "n", out, 0), NoteExtractStatus::TooLarge);
  EXPECT_EQ(backHref, "chap.xhtml#ap");
  EXPECT_TRUE(out.empty());
  EXPECT_EQ(extract(noteDiv("<p>text</p>"), "n", out, 0), NoteExtractStatus::NotANote);
  EXPECT_TRUE(backHref.empty());
}

TEST_F(NoteExtractorTest, UntaggedTooLarge) {
  std::string out;
  const std::string body = noteDiv(std::string("<p>") + kBack + " " + std::string(20 * 1024, 'x') + "</p>");
  EXPECT_EQ(extract(body, "n", out), NoteExtractStatus::TooLarge);
  EXPECT_EQ(backHref, "chap.xhtml#ap");
  EXPECT_TRUE(out.empty());
}

TEST_F(NoteExtractorTest, UntaggedAcrossReadChunks) {
  std::string out;
  for (size_t pad = 900; pad < 1100; ++pad) {
    ASSERT_EQ(extract("<p>" + std::string(pad, ' ') + "</p>" + noteDiv(std::string("<p>") + kBack + " \xC3\xA9</p>"),
                      "n", out),
              NoteExtractStatus::Ok)
        << pad;
  }
}

// The call a back link leads to.
std::string call(const std::string& inner, const char* attrs = "id=\"ap\"") {
  return std::string("<p>Men<a href=\"chap.xhtml#n\" ") + attrs + ">" + inner + "</a>.</p>";
}

TEST_F(NoteExtractorTest, CallNumbered) {
  EXPECT_TRUE(numberedCall(call("1")));
  EXPECT_TRUE(numberedCall(call("[12]")));
  EXPECT_TRUE(numberedCall(call(" (3)&#160;")));
  EXPECT_TRUE(numberedCall(call("*")));
  EXPECT_TRUE(numberedCall(call("**")));
  EXPECT_TRUE(numberedCall(call("<sup>4</sup>")));
}

TEST_F(NoteExtractorTest, CallTextMustBeANumber) {
  EXPECT_FALSE(numberedCall(call("Chapter 1")));
  EXPECT_FALSE(numberedCall(call("")));
  EXPECT_FALSE(numberedCall(call("[]")));
  EXPECT_FALSE(numberedCall(call("1*")));
  EXPECT_FALSE(numberedCall(call("12a")));
  EXPECT_FALSE(numberedCall(call(std::string(100, '1'))));
}

TEST_F(NoteExtractorTest, CallTextMayBeIndented) {
  const std::string indent = "\n" + std::string(40, ' ');
  EXPECT_TRUE(numberedCall(call(indent + "<sup>[1]</sup>" + indent)));
  EXPECT_TRUE(numberedCall(call("&#160;( 12 )&#160;")));
  EXPECT_FALSE(numberedCall(call("1" + indent + "2")));
}

TEST_F(NoteExtractorTest, CallAnchorAroundOrInsideTheLink) {
  EXPECT_TRUE(numberedCall("<p>Men<sup id=\"ap\"><a href=\"chap.xhtml#n\">1</a></sup></p>"));
  EXPECT_TRUE(numberedCall("<p>Men<a href=\"chap.xhtml#n\"><sup id=\"ap\">1</sup></a></p>"));
  EXPECT_TRUE(numberedCall("<p id=\"ap\">Men<a href=\"chap.xhtml#n\">1</a></p>"));
  EXPECT_TRUE(numberedCall("<p>Men<a href=\"x#y\">2</a></p>" + call("1")));
}

TEST_F(NoteExtractorTest, CallMustCarryTheAnchorAndTheHref) {
  EXPECT_FALSE(numberedCall(call("1", "id=\"other\"")));
  EXPECT_FALSE(numberedCall(call("1"), "ap", "chap.xhtml#other"));
  EXPECT_FALSE(numberedCall(call("1"), "nope"));
  EXPECT_FALSE(numberedCall("<p id=\"ap\">Text</p>" + call("1", "")));
  EXPECT_FALSE(numberedCall("<p>Men<a id=\"ap\"></a><a href=\"chap.xhtml#n\">1</a></p>"));
}

TEST_F(NoteExtractorTest, CallBlockNeedsLetters) {
  EXPECT_FALSE(numberedCall("<ol><li><a id=\"ap\" href=\"chap.xhtml#n\">1</a></li><li>Text</li></ol>"));
  EXPECT_FALSE(numberedCall("<div><p>Before</p><p><a id=\"ap\" href=\"chap.xhtml#n\">1</a></p><p>After</p></div>"));
  EXPECT_TRUE(numberedCall("<p><a id=\"ap\" href=\"chap.xhtml#n\">1</a> after</p>"));
  EXPECT_TRUE(numberedCall("<div><p>Before</p><a id=\"ap\" href=\"chap.xhtml#n\">1</a></div>"));
  EXPECT_TRUE(numberedCall("<h1>Title<a id=\"ap\" href=\"chap.xhtml#n\">1</a></h1>"));
  EXPECT_TRUE(numberedCall("<p><a id=\"ap\" href=\"chap.xhtml#n\">1</a> &#233;</p>"));
}

TEST_F(NoteExtractorTest, CallMissingFile) {
  EXPECT_FALSE(isNumberedCall((tempDir.path() / "absent.xhtml").string(), "ap", "chap.xhtml#n"));
}

}  // namespace
