#include <Arduino.h>
#include <Epub/blocks/TextBlock.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include <cstring>

#include "NoteExtractor.h"
#include "src/util/NotePages.h"
#include "test/ScopedTempDir.h"

namespace {

class NotePagesTest : public ::testing::Test {
 protected:
  ScopedTempDir tempDir;
  GfxRenderer renderer;
  std::vector<std::unique_ptr<Page>> pages;

  void SetUp() override {
    ESP = {};
    renderer.sdFont = true;
    Storage.noteTempPath = (tempDir.path() / "notehtml.tmp").string();
  }
  void TearDown() override {
    Storage.noteTempPath.clear();
    ESP = {};
  }

  NotePagesStatus build(const std::string& xhtml, uint16_t width = 440, uint16_t height = 300) {
    return buildNotePages(renderer, nullptr, std::string(xhtml), "OEBPS/text/ch1.xhtml", "3_n1", width, height, pages);
  }

  // Style of the first occurrence of `word` on any page, -1 when absent.
  int wordStyleOf(const char* word) const {
    for (const auto& page : pages) {
      for (const auto& element : page->elements) {
        if (element->getTag() != TAG_PageLine) continue;
        const auto& block = *static_cast<const PageLine*>(element.get())->getBlock();
        for (uint16_t i = 0; i < block.wordCount(); ++i) {
          if (strcmp(block.wordText(i), word) == 0) return block.wordStyle(i);
        }
      }
    }
    return -1;
  }

  std::string writeChapter(const std::string& body) {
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
};

TEST_F(NotePagesTest, LaysOutShortNoteOnOnePage) {
  ASSERT_EQ(build("<html><body><aside><p>1. Lire <i>Chaos</i>, roman.</p></aside></body></html>"), NotePagesStatus::Ok);
  ASSERT_EQ(pages.size(), 1u);
  const int style = wordStyleOf("Chaos");
  ASSERT_GE(style, 0);
  EXPECT_NE(style & EpdFontFamily::ITALIC, 0);
  EXPECT_FALSE(Storage.exists(Storage.noteTempPath.c_str()));
}

TEST_F(NotePagesTest, LongNotePaginates) {
  std::string text;
  for (int i = 0; i < 500; ++i) text += "word ";
  ASSERT_EQ(build("<html><body><aside><p>" + text + "</p></aside></body></html>", 440, 120), NotePagesStatus::Ok);
  EXPECT_GT(pages.size(), 1u);
}

TEST_F(NotePagesTest, EmptyNoteIsEmpty) {
  EXPECT_EQ(build("<html><body><aside></aside></body></html>"), NotePagesStatus::Empty);
  EXPECT_TRUE(pages.empty());
}

TEST_F(NotePagesTest, LowHeapIsLowMemory) {
  ESP.freeHeap = 60 * 1024;
  EXPECT_EQ(build("<html><body><aside><p>x</p></aside></body></html>"), NotePagesStatus::LowMemory);
  EXPECT_EQ(renderer.fontPreparations, 0u);
}

TEST_F(NotePagesTest, ImageBasePathIsPerNote) {
  EXPECT_EQ(noteImageBasePath("/.crosspoint/epub_1", "3_n1"), "/.crosspoint/epub_1/img_note_3_n1_");
  EXPECT_NE(noteImageBasePath("/c", "3_n1"), noteImageBasePath("/c", "3_n2"));
}

TEST_F(NotePagesTest, ExtractedFootnoteSurvivesLayout) {
  const std::string path = writeChapter(
      "<section epub:type=\"footnotes\"><aside epub:type=\"footnote\" id=\"n1\">"
      "<p>1. Lire <i>Chaos</i>, roman.</p></aside></section>");
  std::string xhtml;
  std::string backHref;
  ASSERT_EQ(extractNote(path, "n1", MAX_NOTE_BYTES, xhtml, backHref), NoteExtractStatus::Ok);
  ASSERT_EQ(build(xhtml), NotePagesStatus::Ok);
  EXPECT_GE(wordStyleOf("Chaos"), 0);
}

TEST_F(NotePagesTest, UnextractedFootnoteAsideIsEmpty) {
  EXPECT_EQ(build("<html><body><aside epub:type=\"footnote\" id=\"n1\"><p>Hidden</p></aside></body></html>"),
            NotePagesStatus::Empty);
}

}  // namespace
