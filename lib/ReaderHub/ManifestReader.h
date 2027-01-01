#pragma once
#include <StreamingJsonParser.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "ClientState.h"

namespace readerhub {

// The compact manifest kept for offline display: no descriptions, labels or sort keys.

struct Library {
  std::string id, name, group;  // group: a Group id, "" for none
  bool operator==(const Library&) const = default;
};

struct Group {
  std::string id, name;
  bool operator==(const Group&) const = default;
};

struct Rank {
  uint16_t library;  // index in Manifest::libraries
  int rank;
  bool operator==(const Rank&) const = default;
};

struct Document {
  std::string id, title, site, authors;  // authors joined with ", "
  std::string file;                      // the server's current file version
  int64_t fileSize = 0;
  std::vector<Rank> ranks;
  std::string series;  // "Name #2"; starts with a space when the server has a number without a name
  bool operator==(const Document&) const = default;
};

// "Title (Name #2)", as the Kobo lists a book of a series; the title alone otherwise.
void listTitle(const Document& d, std::string& out);

struct Manifest {
  std::vector<Library> libraries;  // display order
  std::vector<Group> groups;
  std::vector<Document> documents;
  bool operator==(const Manifest&) const = default;
};

// Parses a sync reply fed in chunks, keeping only the compact manifest, the states and the tokens.
// About 2.6 KB (the parser's token buffer): allocate it, do not put it on a task stack.
class ManifestReader {
 public:
  // expectedDocuments: a capacity hint (the previous manifest's size) to avoid vector regrowth.
  explicit ManifestReader(size_t expectedDocuments = 0);
  ManifestReader(const ManifestReader&) = delete;
  ManifestReader& operator=(const ManifestReader&) = delete;

  void feed(const char* data, size_t len);

  // The whole reply parsed, `complete` is true and `count` equals the number of documents.
  bool accepted() const;

  // A reply with more documents is rejected rather than risk running out of memory. Estimate on
  // xtensa, strings and allocator headers included: about 0.9 KB per document between syncs
  // (Document ~0.36 KB, DocState ~0.36 KB, held ~0.2 KB), about 1.5 KB while a reply is adopted
  // (the new manifest and states beside the old manifest): 0.9 MB / 1.5 MB at this cap. PSRAM
  // placement: PsramFirst (src/readerhub/Storage.h).
  static constexpr size_t MAX_DOCUMENTS = 1000;

  Manifest manifest;
  std::vector<AdoptedState> states;   // states[i]: the reading state of manifest.documents[i]
  std::map<std::string, int> tokens;  // cycle token -> cycle number
  std::vector<SaveResult> saves;      // the answers to the request's saves

 private:
  static constexpr int MAX_DEPTH = 6;

  static void sOnKey(void* ctx, const char* key, size_t len);
  static void sOnString(void* ctx, const char* value, size_t len);
  static void sOnNumber(void* ctx, const char* value, size_t len);
  static void sOnBool(void* ctx, bool value);
  static void sOnNull(void* ctx);
  static void sOnStart(void* ctx);
  static void sOnEnd(void* ctx);

  void onValue(const char* value, size_t len, bool isString);
  void readValue(const std::string& key, const char* value, size_t len, bool isString);
  void onStart();
  void onEnd();

  StreamingJsonParser parser;
  std::string keys[MAX_DEPTH + 1];  // keys[d]: the current key of the object at depth d
  int depth = 0;
  int64_t count = -1;
  bool complete = false;
  bool closed = false;
  bool invalid = false;
};

}  // namespace readerhub
