#include <gtest/gtest.h>

#include "DictionaryChoice.h"

using namespace readerhub;

TEST(DictionaryChoice, KeepsThePrimarySubtagInLowerCase) {
  for (const char* tag : {"fr", "FR", "fr-FR", "Fr_ca", " fr-FR\n"}) EXPECT_EQ(primaryLanguage(tag), "fr") << tag;
  EXPECT_EQ(primaryLanguage("fra"), "fra");
  EXPECT_EQ(primaryLanguage("zh-Hant-TW"), "zh");
}

TEST(DictionaryChoice, HasNoLanguageForAnUnusableTag) {
  for (const char* tag : {"", "  ", "-FR", "x-klingon", "f", "12", "français", "abcdefghi"}) {
    EXPECT_EQ(primaryLanguage(tag), "") << tag;
  }
}

TEST(DictionaryChoice, HasNoLanguageForACodeThatNamesNone) {
  // reader-hub writes "und" in every article whose language it does not know.
  for (const char* tag : {"und", "UND", "und-Latn", "mul", "Mul_FR", "zxx", " ZXX-x-a\n"}) {
    EXPECT_EQ(primaryLanguage(tag), "") << tag;
  }
}

TEST(DictionaryChoice, ReadsTheFolderOfALanguage) {
  const char* file = "fr\tWiktionnaire (fr)\nen\tWiktionary en\n";
  EXPECT_EQ(savedDictionary(file, "fr"), "Wiktionnaire (fr)");
  EXPECT_EQ(savedDictionary(file, "en"), "Wiktionary en");
  EXPECT_EQ(savedDictionary(file, "de"), "");
  EXPECT_EQ(savedDictionary(file, ""), "");
}

TEST(DictionaryChoice, IgnoresDamagedAndCutLines) {
  EXPECT_EQ(savedDictionary("", "fr"), "");
  EXPECT_EQ(savedDictionary("garbage\n\n\tx\nfr\t\n", "fr"), "");
  EXPECT_EQ(savedDictionary("garbage\nfr\tA\n", "fr"), "A");
  EXPECT_EQ(savedDictionary("en\tB\nfr\tWiktionn", "fr"), "");
  EXPECT_EQ(savedDictionary("en\tB\nfr\tWiktionn", "en"), "B");
}

TEST(DictionaryChoice, ReplacesAddsAndRemovesOneLanguage) {
  EXPECT_EQ(withDictionary("", "fr", "A"), "fr\tA\n");
  EXPECT_EQ(withDictionary("fr\tA\nen\tB\n", "fr", "C"), "en\tB\nfr\tC\n");
  EXPECT_EQ(withDictionary("fr\tA\nen\tB\n", "fr", ""), "en\tB\n");
  EXPECT_EQ(withDictionary("fr\tA\n", "fr", ""), "");
  EXPECT_EQ(withDictionary("junk\nen\tB\nde\tcu", "fr", "A"), "en\tB\nfr\tA\n");
}

TEST(DictionaryChoice, LeavesAFileWithoutChangeAsItIs) {
  EXPECT_EQ(withDictionary("fr\tA\nen\tB\n", "en", "B"), "fr\tA\nen\tB\n");
  EXPECT_EQ(withDictionary("en\tB\n", "fr", ""), "en\tB\n");
}

TEST(DictionaryChoice, PrefersTheSavedChoiceThenTheGlobalSetting) {
  auto r = resolveDictionary("A", true, "G");
  EXPECT_EQ(r.name, "A");
  EXPECT_EQ(r.source, DictionarySource::Saved);
  r = resolveDictionary("", false, "G");
  EXPECT_EQ(r.name, "G");
  EXPECT_EQ(r.source, DictionarySource::Global);
  r = resolveDictionary("A", false, "G");
  EXPECT_EQ(r.name, "G");
  EXPECT_EQ(r.source, DictionarySource::Missing);
  EXPECT_EQ(resolveDictionary("", false, "").name, "");
}
