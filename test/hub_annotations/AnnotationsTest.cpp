#include <ClippingStore.h>
#include <HalStorage.h>
#include <PersistableStore.h>
#include <gtest/gtest.h>
#include <util/BookmarkFile.h>
#include <util/BookmarkUtil.h>

#include <algorithm>

#include "readerhub/Annotations.h"

// The firmware's versions are in PersistableStore.cpp; like HalStorage::writeFile, this goes through `.tmp`.
bool PersistableStoreBase::writeDocToFile(const char* path, const JsonDocument& doc) {
  std::string json;
  serializeJson(doc, json);
  const std::string tmp = std::string(path) + ".tmp";
  HalFile file;
  if (!Storage.openFileForWrite("TEST", tmp.c_str(), file)) return false;
  const size_t half = json.size() / 2;
  if (file.write(json.data(), half) != half ||
      file.write(json.data() + half, json.size() - half) != json.size() - half) {
    return false;
  }
  return Storage.replaceFile(tmp.c_str(), path);
}

bool PersistableStoreBase::readDocFromFile(const char* path, JsonDocument& doc) {
  HalFile file = Storage.open(path);
  if (!file) return false;
  const std::string json(file.node->bytes.begin(), file.node->bytes.end());
  return !json.empty() && !deserializeJson(doc, json);
}

namespace {

const std::string OLD = "/.reader-hub/doc-v1.epub";
const std::string NEW = "/.reader-hub/doc-v2.epub";

using Texts = std::vector<std::string>;

void highlight(const std::string& book, const Texts& texts) {
  ClippingStore store;
  ASSERT_TRUE(store.loadForBook(book, "Book", "Author", "epub"));
  for (const auto& text : texts) {
    ASSERT_EQ(store.addClipping(0, 0, 0, 1, 0, 0, 1, "Chapter", 0, text, 1, 0, 3), ClippingStore::AddResult::Added);
  }
}

std::string storePath(const std::string& book) {
  const auto card = fake::files;
  fake::files.clear();
  highlight(book, {"any"});
  std::string path;
  for (const auto& [name, node] : fake::files) {
    if (name.ends_with(".bin")) path = name;
  }
  fake::files = card;
  return path;
}

Texts highlights(const std::string& book) {
  ClippingStore store;
  Texts texts;
  if (!store.loadForBook(book, "", "", "epub")) return texts;
  for (size_t i = 0; i < store.clippingCount(); i++) {
    std::string text;
    EXPECT_TRUE(store.readClippingText(i, text));
    texts.push_back(text);
  }
  std::sort(texts.begin(), texts.end());
  return texts;
}

void bookmark(const std::string& book, const Texts& names) {
  std::vector<BookmarkEntry> entries;
  for (const auto& name : names) {
    BookmarkEntry entry{};
    entry.xpath = "/body/" + name;
    entry.summary = name;
    entry.percentage = 0.5f;
    entries.push_back(entry);
  }
  ASSERT_TRUE(BookmarkFile::save(book, entries));
}

Texts bookmarksIn(const std::string& book) {
  std::vector<BookmarkEntry> entries;
  Texts names;
  BookmarkFile::load(book, entries);
  for (const auto& entry : entries) names.push_back(entry.summary);
  std::sort(names.begin(), names.end());
  return names;
}

// A list being replaced is under replaceFile's name until the swap ends.
Texts bookmarks(const std::string& book) {
  const std::string path = BookmarkUtil::getBookmarkPath(book);
  if (!Storage.exists(path.c_str()) && Storage.exists((path + ".bak").c_str())) {
    fake::files[path] = fake::files.at(path + ".bak");
    const Texts names = bookmarksIn(book);
    fake::files.erase(path);
    return names;
  }
  return bookmarksIn(book);
}

Texts merged(Texts a, const Texts& b) {
  a.insert(a.end(), b.begin(), b.end());
  std::sort(a.begin(), a.end());
  a.erase(std::unique(a.begin(), a.end()), a.end());
  return a;
}

bool contains(const Texts& in, const Texts& all) {
  return std::all_of(all.begin(), all.end(), [&](const auto& t) { return std::count(in.begin(), in.end(), t); });
}

struct Card {
  Texts oldHighlights, oldBookmarks, newHighlights, newBookmarks;

  void write() const {
    fake::reset();
    Storage.mkdir("/.crosspoint");
    Storage.mkdir("/.crosspoint/bookmarks");
    fake::add(OLD);
    fake::add(NEW);
    if (!oldHighlights.empty()) highlight(OLD, oldHighlights);
    if (!newHighlights.empty()) highlight(NEW, newHighlights);
    if (!oldBookmarks.empty()) bookmark(OLD, oldBookmarks);
    if (!newBookmarks.empty()) bookmark(NEW, newBookmarks);
  }

  // Everything is on the new version, once, and nothing is left of the old one.
  void expectCarried() const {
    EXPECT_EQ(highlights(NEW), merged(oldHighlights, newHighlights));
    EXPECT_EQ(bookmarks(NEW), merged(oldBookmarks, newBookmarks));
    EXPECT_FALSE(Storage.exists(OLD.c_str()));
    EXPECT_TRUE(Storage.exists(NEW.c_str()));
    EXPECT_TRUE(highlights(OLD).empty());
    EXPECT_FALSE(Storage.exists(BookmarkUtil::getBookmarkPath(OLD).c_str()));
  }
};

// Cuts the power after each change to the card in turn: nothing is lost there, and the next run ends the job.
void cutEverywhere(const Card& card, void (*prepare)() = nullptr) {
  int cuts = 0;
  for (;; cuts++) {
    SCOPED_TRACE("power cut after " + std::to_string(cuts) + " changes");
    card.write();
    if (prepare) prepare();
    fake::powerLeft = cuts;
    readerhub::removeSupersededFile(OLD, NEW);
    const bool uncut = fake::powerLeft != 0;
    fake::powerLeft = -1;
    ASSERT_TRUE(contains(merged(highlights(OLD), highlights(NEW)), merged(card.oldHighlights, card.newHighlights)));
    ASSERT_TRUE(contains(merged(bookmarks(OLD), bookmarks(NEW)), merged(card.oldBookmarks, card.newBookmarks)));
    // reconcileHeldFiles() runs it again for as long as the old file is there.
    if (Storage.exists(OLD.c_str())) {
      ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
      card.expectCarried();
    } else {
      EXPECT_EQ(highlights(NEW), merged(card.oldHighlights, card.newHighlights));
      EXPECT_EQ(bookmarks(NEW), merged(card.oldBookmarks, card.newBookmarks));
    }
    if (::testing::Test::HasFailure() || uncut) break;
  }
  EXPECT_GT(cuts, 0);
}

}  // namespace

TEST(HubAnnotations, CarriedToTheNewVersion) {
  const Card card{{"one", "two"}, {"mark"}, {}, {}};
  card.write();
  ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
  card.expectCarried();
}

TEST(HubAnnotations, PowerCutOntoAPlainNewVersion) { cutEverywhere({{"one", "two", "three"}, {"a", "b"}, {}, {}}); }

TEST(HubAnnotations, PowerCutOntoAnAnnotatedNewVersion) {
  cutEverywhere({{"one", "two"}, {"a", "b"}, {"mine"}, {"a", "mine"}});
}

// What a power cut during a save leaves: the file only under its backup name.
void interrupted(const std::string& path) { ASSERT_TRUE(Storage.rename(path.c_str(), (path + ".bak").c_str())); }

TEST(HubAnnotations, InterruptedBookmarkSaveIsCarried) {
  for (const Card& card : {Card{{}, {"a"}, {}, {}}, Card{{}, {"a"}, {}, {"b"}}}) {
    card.write();
    interrupted(BookmarkUtil::getBookmarkPath(OLD));
    ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
    card.expectCarried();
  }
}

TEST(HubAnnotations, InterruptedHighlightSaveIsCarried) {
  const Card card{{"one"}, {}, {}, {}};
  card.write();
  std::string store;
  for (const auto& [path, node] : fake::files) {
    if (path.ends_with(".bin")) store = path;
  }
  interrupted(store);
  ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
  card.expectCarried();
}

TEST(HubAnnotations, OntoAVersionWithItsHighlightsAllDeleted) {
  const Card card{{"one"}, {}, {}, {}};
  const auto emptied = [] {
    highlight(NEW, {"gone"});
    ClippingStore store;
    ASSERT_TRUE(store.loadForBook(NEW, "", "", "epub"));
    ASSERT_TRUE(store.removeClippingAt(0));
  };
  cutEverywhere(card, emptied);
  // The same, with the backup of an earlier save that the card did not remove.
  const auto staleBackup = [] {
    highlight(NEW, {"gone"});
    const std::string store = storePath(NEW);
    const auto before = std::make_shared<fake::Node>(*fake::files.at(store));
    ClippingStore clippings;
    ASSERT_TRUE(clippings.loadForBook(NEW, "", "", "epub"));
    ASSERT_TRUE(clippings.removeClippingAt(0));
    fake::files[store + ".bak"] = before;
  };
  cutEverywhere(card, staleBackup);
  for (const auto prepare : {+emptied, +staleBackup}) {
    card.write();
    prepare();
    fake::failRemovePath = storePath(NEW) + ".bak";
    readerhub::removeSupersededFile(OLD, NEW);
    fake::failRemovePath.clear();
    EXPECT_EQ(merged(highlights(OLD), highlights(NEW)), Texts{"one"});
  }
}

TEST(HubAnnotations, SeveralOldVersions) {
  const std::string older = "/.reader-hub/doc-v0.epub";
  Card{{"one"}, {"a"}, {}, {}}.write();
  fake::add(older);
  highlight(older, {"zero"});
  bookmark(older, {"z"});
  ASSERT_TRUE(readerhub::removeSupersededFile(older, NEW));
  ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
  EXPECT_EQ(highlights(NEW), (Texts{"one", "zero"}));
  EXPECT_EQ(bookmarks(NEW), (Texts{"a", "z"}));
}

TEST(HubAnnotations, NothingToCarry) {
  const Card card{{}, {}, {}, {}};
  card.write();
  ASSERT_TRUE(readerhub::removeSupersededFile(OLD, NEW));
  card.expectCarried();
}

TEST(HubAnnotations, UnreadableHighlightsKeepTheOldVersion) {
  Card{{"one"}, {"a"}, {}, {}}.write();
  for (auto& [path, node] : fake::files) {
    if (path.ends_with(".bin")) node->bytes.pop_back();
  }
  EXPECT_FALSE(readerhub::removeSupersededFile(OLD, NEW));
  EXPECT_TRUE(Storage.exists(OLD.c_str()));
  EXPECT_EQ(bookmarks(OLD), Texts{"a"});
}
