// Review Focus 5: a 500-document manifest with descriptions parses with bounded memory.
// Counts heap bytes through a global operator new for this test binary.
#include <gtest/gtest.h>
#include <malloc.h>

#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>

#include "ManifestReader.h"
#include "ReaderHubClient.h"

namespace {
size_t heapNow = 0, heapPeak = 0;
}

void* operator new(size_t n) {
  void* p = std::malloc(n ? n : 1);
  if (!p) throw std::bad_alloc();
  heapNow += malloc_usable_size(p);
  if (heapNow > heapPeak) heapPeak = heapNow;
  return p;
}
void operator delete(void* p) noexcept {
  if (!p) return;
  heapNow -= malloc_usable_size(p);
  std::free(p);
}
void operator delete(void* p, size_t) noexcept { operator delete(p); }

namespace {

// One document as reader-hub sends it, with a description of descriptionLength bytes.
std::string document(int i, size_t descriptionLength) {
  char head[512];
  snprintf(head, sizeof(head),
           R"({"id":"doc-%04d-5c1e-4a6f-4f0e-9a43-1d2f3e4a","source":"bookorbit","title":"A book title number %d",)"
           R"("site":"","lang":"fr","description":")",
           i, i);
  std::string out = head;
  out.append(descriptionLength, 'x');
  char tail[640];
  snprintf(tail, sizeof(tail),
           R"(","authors":["Author %d","Second Author"],"labels":["a","b"],"series":"","series_index":0,)"
           R"("added_at":"2026-11-01T10:00:00Z","file":"%064d","file_size":123456,)"
           R"("state":{"cycle":1,"status":"reading","position":{"format":1,"file":"%064d","spine":3,)"
           R"("fraction":0.25,"approximate":true},"position_rev":2,"position_write_id":"w-%d"},)"
           R"("ranks":{"books":%d,"all":%d}})",
           i, i, i, i, i, i);
  return out + tail;
}

struct Measure {
  size_t reply = 0;      // bytes fed
  size_t firstPeak = 0;  // first sync into an empty client, above the heap in use before
  size_t peak = 0;       // a second sync: the previous manifest is kept until the new one is accepted
  size_t kept = 0;       // the client's state afterwards, held files map included
};

// Streams a reply in 1 KB chunks, generated document by document so it is never whole in RAM.
size_t feedReply(ManifestReader& reader, size_t docs, size_t descriptionLength) {
  size_t fed = 0;
  std::string pending =
      R"({"libraries":[{"id":"books","name":"Livres","group":"","sources":[],"labels":[],"status":"any","sort":[]},)"
      R"({"id":"all","name":"Tout","group":"","sources":[],"labels":[],"status":"any","sort":[]}],"groups":[],"documents":[)";
  pending.reserve(8192 + 2 * descriptionLength);
  const auto drain = [&](bool all) {
    size_t off = 0;
    while (pending.size() - off >= 1024 || (all && off < pending.size())) {
      const size_t n = std::min<size_t>(1024, pending.size() - off);
      reader.feed(pending.data() + off, n);
      fed += n;
      off += n;
    }
    pending.erase(0, off);
  };
  for (size_t i = 0; i < docs; i++) {
    if (i) pending += ',';
    // Every tenth description is longer than the parser's token buffer.
    pending += document(static_cast<int>(i), i % 10 == 0 ? descriptionLength * 2 : descriptionLength);
    drain(false);
  }
  pending += R"(],"tokens":{},"saves":[],"count":)" + std::to_string(docs) + R"(,"complete":true})";
  drain(true);
  return fed;
}

Measure measure(size_t docs, size_t descriptionLength) {
  Measure m;
  const size_t base = heapNow;
  ReaderHubClient c(+[](void*) { return std::string("id"); }, nullptr);
  for (int sync = 0; sync < 2; sync++) {
    heapPeak = heapNow;
    auto reader = std::make_unique<ManifestReader>(c.manifest.documents.size());
    m.reply = feedReply(*reader, docs, descriptionLength);
    EXPECT_TRUE(c.applyReply(*reader, {}, {}).accepted);
    reader.reset();
    (sync == 0 ? m.firstPeak : m.peak) = heapPeak - base;
    if (sync == 0) {
      // The downloads are done: the next sync has nothing to fetch.
      for (const Document& d : c.manifest.documents) c.held[d.id] = d.file;
    }
  }
  EXPECT_EQ(c.docs.size(), docs);
  EXPECT_EQ(c.manifest.documents.size(), docs);
  m.kept = heapNow - base;
  return m;
}

}  // namespace

TEST(ManifestMemory, FiveHundredDocumentsParseWithBoundedMemory) {
  const Measure with = measure(500, 1500);
  const Measure without = measure(500, 0);
  printf("[memory] 500 docs, reply %zu bytes: first sync peak %zu, next sync peak %zu, kept %zu\n", with.reply,
         with.firstPeak, with.peak, with.kept);
  printf("[memory] same without descriptions, reply %zu bytes: first %zu, next %zu, kept %zu\n", without.reply,
         without.firstPeak, without.peak, without.kept);
  printf("[memory] sizeof Document %zu, DocState %zu, ManifestReader %zu\n", sizeof(Document), sizeof(DocState),
         sizeof(ManifestReader));
  EXPECT_GT(with.reply, 800000u);
  // Descriptions are never kept: the peak does not grow with the reply.
  EXPECT_LT(with.peak, without.peak + 4096);
  EXPECT_LT(with.firstPeak, without.firstPeak + 4096);
  // About 2 KB per document on this 64-bit host, old and new manifest together; the device
  // reading (32-bit, smaller) comes from the emulator in Task 7.
  EXPECT_LT(with.peak, 500u * 2500u);
}

TEST(ManifestMemory, TooManyDocumentsAreRejected) {
  ManifestReader r;
  feedReply(r, ManifestReader::MAX_DOCUMENTS + 1, 0);
  EXPECT_FALSE(r.accepted());
  EXPECT_LE(r.manifest.documents.size(), ManifestReader::MAX_DOCUMENTS);
}
