#include <gtest/gtest.h>

#include "View.h"

using namespace readerhub;

namespace {

// Group "news" (collections "feeds" and "later"), then the ungrouped "books".
ReaderHubClient client(const std::initializer_list<const char*> heldIn) {
  ReaderHubClient c(nullptr, nullptr);  // no update is queued: no id to make
  c.manifest.groups = {{"news", "News"}};
  c.manifest.libraries = {{"feeds", "Feeds", "news"}, {"later", "Later", "news"}, {"books", "Books", ""}};
  for (const char* library : heldIn) {
    for (size_t i = 0; i < c.manifest.libraries.size(); i++) {
      if (c.manifest.libraries[i].id != library) continue;
      Document d;
      d.id = "in-" + std::string(library);
      d.ranks = {{uint16_t(i), 0}};
      c.held[d.id] = "v1";
      c.manifest.documents.push_back(d);
    }
  }
  return c;
}

ViewIds ids(const char* group, const char* library) { return {group, library}; }

}  // namespace

TEST(ViewTest, ResolvesARememberedView) {
  const auto c = client({});
  const View later = resolveView(c.manifest, "news", "later");
  EXPECT_EQ(later.group, 0);
  EXPECT_EQ(later.library, 1);
  const View news = resolveView(c.manifest, "news", ALL_ID);
  EXPECT_EQ(news.group, 0);
  EXPECT_EQ(news.library, View::ALL);
  const View everything = resolveView(c.manifest, "", ALL_ID);
  EXPECT_EQ(everything.group, -1);
  EXPECT_EQ(everything.library, View::ALL);
}

TEST(ViewTest, NothingRememberedIsTheFirstCollection) {
  const View v = resolveView(client({}).manifest, "", "");
  EXPECT_EQ(v.group, 0);
  EXPECT_EQ(v.library, 0);
}

TEST(ViewTest, AVanishedCollectionGivesItsGroupElseEverything) {
  const auto c = client({});
  const View inGroup = resolveView(c.manifest, "news", "gone");
  EXPECT_EQ(inGroup.group, 0);
  EXPECT_EQ(inGroup.library, View::ALL);
  for (const char* group : {"gone", ""}) {
    const View root = resolveView(c.manifest, group, "gone");
    EXPECT_EQ(root.group, -1) << group;
    EXPECT_EQ(root.library, View::ALL) << group;
  }
}

TEST(ViewTest, NoManifestShowsNothing) {
  EXPECT_EQ(resolveView(Manifest{}, "news", "later").library, -1);
  EXPECT_EQ(resolveView(Manifest{}, "", "").library, -1);
}

TEST(ViewTest, RestoresAViewWithDocuments) {
  const auto c = client({"later", "books"});
  for (const ViewIds& v : {ids("news", "later"), ids("news", ALL_ID), ids("", "books"), ids("", ALL_ID)}) {
    EXPECT_EQ(restoreView(c, v), v) << v.group << "/" << v.library;
  }
}

TEST(ViewTest, AnEmptiedCollectionGivesItsGroup) {
  EXPECT_EQ(restoreView(client({"later"}), ids("news", "feeds")), ids("news", ALL_ID));
}

TEST(ViewTest, AnEmptiedGroupOrUngroupedCollectionGivesEverything) {
  const auto c = client({"books"});
  EXPECT_EQ(restoreView(c, ids("news", "feeds")), ids("", ALL_ID));
  EXPECT_EQ(restoreView(c, ids("news", ALL_ID)), ids("", ALL_ID));
  EXPECT_EQ(restoreView(client({"later"}), ids("", "books")), ids("", ALL_ID));
}

TEST(ViewTest, AMovedCollectionIsFollowed) {
  EXPECT_EQ(restoreView(client({"books"}), ids("news", "books")), ids("", "books"));
}

TEST(ViewTest, AVanishedCollectionIsRestoredToItsParent) {
  const auto c = client({"later"});
  EXPECT_EQ(restoreView(c, ids("news", "gone")), ids("news", ALL_ID));
  EXPECT_EQ(restoreView(c, ids("gone", "gone")), ids("", ALL_ID));
}

TEST(ViewTest, KeepsAViewWhoseDocumentsAreNotDownloaded) {
  auto c = client({"later", "books"});
  c.held.erase("in-later");
  for (const ViewIds& v : {ids("news", "later"), ids("news", ALL_ID)}) {
    EXPECT_EQ(restoreView(c, v), v) << v.group << "/" << v.library;
  }
}

TEST(ViewTest, KeepsTheViewWithNothingToCompareIt) {
  EXPECT_EQ(restoreView(client({}), ids("news", "feeds")), ids("news", "feeds"));
  EXPECT_EQ(restoreView(ReaderHubClient(nullptr, nullptr), ids("news", "feeds")), ids("news", "feeds"));
  EXPECT_EQ(restoreView(client({"books"}), ids("", "")), ids("", ""));
}

TEST(ViewTest, KeepsTheViewAsText) {
  EXPECT_EQ(parseViewIds(formatViewIds(ids("news", "later"))), ids("news", "later"));
  EXPECT_EQ(parseViewIds(formatViewIds(ids("", ALL_ID))), ids("", ALL_ID));
  for (const char* broken : {"", "news", "news\nlat"}) EXPECT_EQ(parseViewIds(broken), ids("", "")) << broken;
}
