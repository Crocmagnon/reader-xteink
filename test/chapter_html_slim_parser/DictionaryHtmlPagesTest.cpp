#include <Arduino.h>
#include <Epub/blocks/TextBlock.h>
#include <GfxRenderer.h>
#include <HalStorage.h>
#include <gtest/gtest.h>

#include "src/util/DictHtmlPages.h"
#include "test/ScopedTempDir.h"

namespace {

class DictionaryHtmlPagesTest : public ::testing::Test {
 protected:
  ScopedTempDir tempDir;
  GfxRenderer renderer;
  std::vector<std::unique_ptr<Page>> pages;

  void SetUp() override {
    ESP = {};
    renderer.sdFont = true;
    Storage.dictionaryTempPath = (tempDir.path() / "dicthtml.tmp").string();
  }
  void TearDown() override {
    Storage.dictionaryTempPath.clear();
    ESP = {};
  }

  std::string words() const {
    std::string text;
    for (const auto& page : pages) {
      for (const auto& element : page->elements) {
        if (element->getTag() != TAG_PageLine) continue;
        const auto& block = *static_cast<const PageLine*>(element.get())->getBlock();
        for (uint16_t i = 0; i < block.wordCount(); ++i) text += std::string(block.wordText(i)) + "|";
      }
    }
    return text;
  }

  void expectEarlyStop(uint32_t freeHeap, uint32_t maxAllocHeap) {
    std::string definition;
    for (int i = 0; i < 100; ++i) definition += "<p>one two three four five six seven eight</p>";
    renderer.onFontPrepare = [=] {
      ESP.freeHeap = freeHeap;
      ESP.maxAllocHeap = maxAllocHeap;
    };
    EXPECT_FALSE(buildDictionaryHtmlPages(renderer, definition, 160, 16, pages));
    EXPECT_TRUE(pages.empty());
    EXPECT_EQ(renderer.fontPreparations, 1u);
    EXPECT_FALSE(Storage.exists(Storage.dictionaryTempPath.c_str()));
  }
};

TEST_F(DictionaryHtmlPagesTest, SmallDefinitionKeepsStyledPages) {
  ASSERT_TRUE(buildDictionaryHtmlPages(renderer, "<p>one <b>two</b> three</p>", 160, 64, pages));
  ASSERT_EQ(pages.size(), 1u);
  EXPECT_FALSE(pages.front()->elements.empty());
  EXPECT_FALSE(Storage.exists(Storage.dictionaryTempPath.c_str()));
}

TEST_F(DictionaryHtmlPagesTest, HtmlEntitiesKeepStyledPages) {
  ASSERT_TRUE(buildDictionaryHtmlPages(renderer, "<p>one&nbsp;two &mdash; three</p>", 440, 64, pages));
  EXPECT_NE(words().find("two"), std::string::npos);
  EXPECT_NE(words().find("\u2014"), std::string::npos);
  EXPECT_EQ(words().find("nbsp"), std::string::npos);
}

TEST_F(DictionaryHtmlPagesTest, XmlAndNumericEntitiesStayEscaped) {
  ASSERT_TRUE(buildDictionaryHtmlPages(renderer, "<p>a &lt; b &amp; c &#61; d</p>", 440, 64, pages));
  EXPECT_EQ(words(), "a|<|b|&|c|=|d|");
}

TEST_F(DictionaryHtmlPagesTest, UnknownEntityIsShownAsText) {
  ASSERT_TRUE(buildDictionaryHtmlPages(renderer, "<p>one &bogus; two</p>", 440, 64, pages));
  EXPECT_EQ(words(), "one|&bogus;|two|");
}

TEST_F(DictionaryHtmlPagesTest, LowHeadroomStopsBeforePreparingAnotherParagraph) {
  expectEarlyStop(30 * 1024, UINT32_MAX);
}

TEST_F(DictionaryHtmlPagesTest, FragmentationStopsBeforePreparingAnotherParagraph) {
  expectEarlyStop(UINT32_MAX, 24 * 1024);
}

TEST_F(DictionaryHtmlPagesTest, LowEntryHeapAvoidsStartingParser) {
  ESP.freeHeap = 60 * 1024;
  EXPECT_FALSE(buildDictionaryHtmlPages(renderer, "<p>one two three</p>", 160, 16, pages));
  EXPECT_TRUE(pages.empty());
  EXPECT_EQ(renderer.fontPreparations, 0u);
}

TEST_F(DictionaryHtmlPagesTest, PageCountLimitAlsoStopsParsing) {
  std::string definition;
  for (int i = 0; i < 100; ++i) definition += "<p>one two three four five six seven eight</p>";
  EXPECT_FALSE(buildDictionaryHtmlPages(renderer, definition, 160, 16, pages));
  EXPECT_TRUE(pages.empty());
  EXPECT_LT(renderer.fontPreparations, 100u);
  EXPECT_FALSE(Storage.exists(Storage.dictionaryTempPath.c_str()));
}

}  // namespace
