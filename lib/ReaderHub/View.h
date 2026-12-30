#pragma once
#include <string>
#include <string_view>

#include "ReaderHubClient.h"

// What the reader-hub screen lists, and how it is remembered between openings.
namespace readerhub {

// ViewIds::library for every document of ViewIds::group (or of everything).
constexpr const char* ALL_ID = "*";

// Ids: a sync may renumber the manifest. Both empty: nothing remembered.
struct ViewIds {
  std::string group, library;
  bool operator==(const ViewIds&) const = default;
};

// Indexes in the manifest: a collection (library >= 0, group its own), a group's or all documents (library ALL),
// nothing (library -1, no manifest).
struct View {
  static constexpr int ALL = -2;
  int group = -1, library = -1;
};

// The view of those ids. A vanished collection gives its group's documents, else all of them; nothing remembered
// gives the first collection.
View resolveView(const Manifest& m, const std::string& group, const std::string& library);

// The view to reopen: as resolveView(), then up to the group, then to everything, while the manifest has no document
// in it: one not downloaded yet still counts. Kept as it is when the card has no document at all.
ViewIds restoreView(const ReaderHubClient& client, const ViewIds& remembered);

// The file the view is kept in: the group id then the collection id, one per line. Nothing remembered for anything
// else, a cut file included.
std::string formatViewIds(const ViewIds& ids);
ViewIds parseViewIds(std::string_view text);

}  // namespace readerhub
