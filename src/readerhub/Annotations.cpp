#include "Annotations.h"

#include <HalStorage.h>
#include <Logging.h>
#include <Memory.h>

#include <algorithm>
#include <cstring>
#include <vector>

#include "ClippingStore.h"
#include "util/BookCacheUtils.h"
#include "util/BookmarkFile.h"
#include "util/BookmarkUtil.h"

#define TAG "RHUB"

namespace readerhub {
namespace {

// Copies the highlights `to` does not have yet; `from` keeps them all.
bool copyClippings(const std::string& from, const std::string& to, unsigned& copied) {
  // Own instances: the global store belongs to the open book. Heap: an index of blocks, too large for the task stack.
  auto source = makeUniqueNoThrow<ClippingStore>();
  auto target = makeUniqueNoThrow<ClippingStore>();
  if (!source || !target) {
    LOG_ERR(TAG, "OOM: clipping stores");
    return false;
  }
  if (!source->loadForBook(from, "", "", "epub")) return false;
  if (!source->hasClippings()) return true;
  // Ids first, saved in `from`: they tell an interrupted copy what `to` already holds.
  if (!source->prepareSync() || !target->loadForBook(to, "", "", "epub")) return false;
  std::string text;
  for (size_t i = 0; i < source->clippingCount(); i++) {
    const Clipping& clipping = *source->clippingAt(i);
    bool there = false;
    for (size_t j = 0; j < target->clippingCount() && !there; j++) {
      there = strcmp(target->clippingAt(j)->id, clipping.id) == 0;
    }
    if (there) continue;
    if (!source->readClippingText(clipping, text) || !target->applyRemote(clipping, text, false)) return false;
    copied++;
  }
  return true;
}

bool moveBookmarks(const std::string& from, const std::string& to, unsigned& moved) {
  const std::string source = BookmarkUtil::getBookmarkPath(from);
  const std::string target = BookmarkUtil::getBookmarkPath(to);
  const std::string backup = target + ".bak";  // HalStorage::replaceFile's
  if (!Storage.exists(target.c_str()) && Storage.exists(backup.c_str()) &&
      !Storage.rename(backup.c_str(), target.c_str())) {
    return false;
  }
  if (!Storage.exists(source.c_str())) return true;
  std::vector<BookmarkEntry> theirs;
  if (!BookmarkFile::load(from, theirs)) return false;
  if (!Storage.exists(target.c_str())) {
    if (!Storage.rename(source.c_str(), target.c_str())) return false;
    moved += theirs.size();
    return true;
  }
  std::vector<BookmarkEntry> ours;
  if (!BookmarkFile::load(to, ours)) return false;
  const size_t before = ours.size();
  for (BookmarkEntry& entry : theirs) {
    const bool there = std::any_of(ours.begin(), ours.end(), [&](const BookmarkEntry& o) {
      return o.xpath == entry.xpath && o.percentage == entry.percentage;
    });
    if (!there) ours.push_back(std::move(entry));
  }
  if (ours.size() == before) return true;
  // BookmarkFile writes in place: written beside, then swapped in, so a cut keeps the previous list.
  const std::string beside = to + "-merged.epub";
  const std::string besideFile = BookmarkUtil::getBookmarkPath(beside);
  Storage.remove(besideFile.c_str());
  if (!BookmarkFile::save(beside, ours) || !BookmarkFile::load(beside, theirs) || theirs.size() != ours.size() ||
      !Storage.replaceFile(besideFile.c_str(), target.c_str())) {
    return false;
  }
  moved += ours.size() - before;
  return true;
}

}  // namespace

bool removeSupersededFile(const std::string& old, const std::string& kept) {
  unsigned clippings = 0;
  unsigned bookmarks = 0;
  if (!copyClippings(old, kept, clippings) || !moveBookmarks(old, kept, bookmarks)) {
    LOG_ERR(TAG, "annotations NOT carried to %s: keeping %s", kept.c_str(), old.c_str());
    return false;
  }
  LOG_INF(TAG, "%u highlights and %u bookmarks carried to %s", clippings, bookmarks, kept.c_str());
  if (!removeBookFile(old)) return false;
  // What is left of it, once merged.
  const std::string marks = BookmarkUtil::getBookmarkPath(old);
  if (Storage.exists(marks.c_str())) Storage.remove(marks.c_str());
  return true;
}

}  // namespace readerhub
