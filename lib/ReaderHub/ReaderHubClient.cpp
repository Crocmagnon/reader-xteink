#include "ReaderHubClient.h"

#include <Logging.h>

#include <algorithm>

#include "Position.h"
#include "WireJson.h"

namespace readerhub {

namespace {

bool isStatus(const Update& u) { return u.kind != Update::SetPosition; }

// reader-hub restored from a backup: its cycles or its revisions went back, or the revision came back to the same
// number for another write.
bool isRestored(const DocState& d, const AdoptedState& s) {
  return s.cycle < d.cycle || s.positionRev < d.positionRev ||
         (d.positionRev > 0 && s.positionRev == d.positionRev && d.positionWriteId &&
          *d.positionWriteId != s.positionWriteId);
}

// No page read here goes with the server's state: turned "reading" or "read" from unread, or a newer cycle.
bool startedElsewhere(const DocState& d, const AdoptedState& s) {
  // The status here stays "unread" until a reply, after pages have been read.
  const bool pageRead = d.localPosition && (d.localPosition->spine > 0 || d.localPosition->fraction > 0);
  return s.cycle > d.cycle || (!pageRead && d.status == "unread" && s.status != "unread");
}

// reader-hub never takes a read mark back within a cycle: one it had taken and no longer shows was lost in a restore.
bool isReadLost(const DocState& d, const AdoptedState& s) {
  return d.status == "read" && s.status != "read" && s.cycle <= d.cycle;
}

}  // namespace

Update ReaderHubClient::makeUpdate(const std::string& doc, const DocState& d, const Update::Kind kind,
                                   const Position* position) {
  Update u;
  u.id = newId(rngCtx);
  u.documentId = doc;
  if (d.pendingCycleToken.empty()) {
    u.cycle = d.cycle;
  } else {
    u.cycleToken = d.pendingCycleToken;
  }
  u.kind = kind;
  u.baseRev = d.positionRev;
  u.prevWriteId = d.lastWriteId;
  if (position) {
    // Every position sent is a format-1 approximation, whatever it was copied from.
    u.position = *position;
    u.position->format = 1;
    u.position->approximate = true;
  }
  return u;
}

void ReaderHubClient::queueSetPosition(const std::string& doc, const Position& position) {
  const auto it = docs.find(doc);
  if (it == docs.end()) return;
  DocState& d = it->second;
  if (d.localPosition == position) return;
  Update u = makeUpdate(doc, d, Update::SetPosition, &position);
  // An unsent position of the same cycle is replaced; the server never saw it, so its base stays. The last one: a
  // refusal can leave several.
  const auto unsent = std::find_if(queue.rbegin(), queue.rend(), [&](const Update& q) {
    return q.documentId == doc && q.kind == Update::SetPosition && !q.sent && q.cycle == u.cycle &&
           q.cycleToken == u.cycleToken;
  });
  if (unsent != queue.rend()) {
    u.baseRev = unsent->baseRev;
    u.prevWriteId = unsent->prevWriteId;
    *unsent = u;
  } else {
    queue.push_back(u);
  }
  d.lastWriteId = u.id;
  d.localPosition = position;
  toApply.erase(doc);  // read here since: the server decides between the two
}

void ReaderHubClient::queueMarkRead(const std::string& doc) {
  const auto it = docs.find(doc);
  if (it == docs.end() || status(doc) == "read") return;
  queue.push_back(makeUpdate(doc, it->second, Update::MarkRead));
}

void ReaderHubClient::queueMarkUnread(const std::string& doc) {
  const auto it = docs.find(doc);
  if (it == docs.end() || status(doc) == "unread") return;
  DocState& d = it->second;
  Update u = makeUpdate(doc, d, Update::MarkUnread);
  u.newCycleToken = newId(rngCtx);
  // The server records the unread as the position's last write, and restarts the position.
  d.lastWriteId = u.id;
  d.pendingCycleToken = u.newCycleToken;
  d.localPosition.reset();
  toApply.erase(doc);
  queue.push_back(std::move(u));
}

bool ReaderHubClient::queueSave(const std::string& url) {
  for (const SaveRequest& s : saves) {
    if (s.url == url) return false;
  }
  saves.push_back(SaveRequest{newId(rngCtx), url});
  return true;
}

std::string ReaderHubClient::buildRequest(std::vector<std::string>& sentIds) {
  sentIds.clear();
  // Answering it would drop queued positions the server may then have: their writes would look like another device's.
  candidate.reset();
  sentIds.reserve(queue.size());
  for (Update& u : queue) {
    u.sent = true;
    sentIds.push_back(u.id);
  }
  return encodeSyncRequest(queue, held, saves);
}

std::string ReaderHubClient::status(const std::string& doc) const {
  const auto it = docs.find(doc);
  if (it == docs.end()) return "unread";
  std::string s = it->second.status;
  for (const Update& u : queue) {
    if (u.documentId != doc) continue;
    if (u.kind == Update::MarkRead) s = "read";
    if (u.kind == Update::MarkUnread) s = "unread";
    if (u.kind == Update::SetPosition && u.position && s == "unread" &&
        (u.position->spine > 0 || u.position->fraction > 0)) {
      s = "reading";
    }
  }
  return s;
}

size_t ReaderHubClient::pendingDownloads(const std::string& skip) const {
  return std::count_if(manifest.documents.begin(), manifest.documents.end(), [&](const Document& d) {
    const auto h = held.find(d.id);
    return d.id != skip && (h == held.end() || h->second != d.file);
  });
}

std::optional<Position> ReaderHubClient::positionToApply(const std::string& doc) const {
  const auto it = toApply.find(doc);
  if (it == toApply.end()) return std::nullopt;
  return it->second.position;
}

bool ReaderHubClient::candidateValid(const std::string& doc, const int64_t rev) const {
  if (!candidate || candidate->doc != doc || candidate->rev != rev) return false;
  const auto d = docs.find(doc);
  return d != docs.end() && rev > d->second.positionRev && d->second.pendingCycleToken.empty();
}

void ReaderHubClient::dropQueuedPositions(const std::string& doc, DocState& d) {
  const auto dropped = [&](const Update& u) { return u.documentId == doc && u.kind == Update::SetPosition; };
  const auto first = std::find_if(queue.begin(), queue.end(), dropped);
  if (first == queue.end()) return;
  // None was sent: lastWriteId goes back to the write they follow, or the next reply would not know it.
  d.lastWriteId = first->prevWriteId;
  queue.erase(std::remove_if(first, queue.end(), dropped), queue.end());
}

bool ReaderHubClient::resendAfterRestore(const std::string& doc, DocState& d, const AdoptedState& s,
                                         const bool theirs) {
  const auto position = [&](const Update& u) { return u.documentId == doc && u.kind == Update::SetPosition; };
  const bool queued = std::any_of(queue.begin(), queue.end(), position);
  const bool resend = !queued && !theirs && d.localPosition;
  const bool ours = queued || resend;
  // Positions of two cycles do not compare: ours, of the later one, wins.
  const int64_t base = ours && s.cycle < d.cycle ? s.positionRev : 0;
  const int64_t before = d.positionRev;
  d.positionRev = base;
  d.positionWriteId.reset();
  if (base > 0) d.positionWriteId = s.positionWriteId;
  toApply.erase(doc);
  if (resend) {
    Update u = makeUpdate(doc, d, Update::SetPosition, &*d.localPosition);
    d.lastWriteId = u.id;
    queue.push_back(std::move(u));
  }
  for (Update& u : queue) {
    if (!position(u)) continue;
    u.baseRev = base;
    // reader-hub refuses a cycle it has not reached.
    if (u.cycleToken.empty()) u.cycle = std::min(u.cycle, s.cycle);
  }
  LOG_INF("RHUB", "%s: restored server, revision %lld after %lld, %s", doc.c_str(),
          static_cast<long long>(s.positionRev), static_cast<long long>(before),
          ours ? (base ? "ours sent back as current" : "ours sent back without a base") : "nothing of ours to send");
  return ours;
}

void ReaderHubClient::resendRead(const std::string& doc) {
  LOG_INF("RHUB", "%s: read mark lost by a restored server, sent again", doc.c_str());
  queueMarkRead(doc);
}

bool ReaderHubClient::positionLanded(const std::string& doc, const int64_t rev) {
  const auto d = docs.find(doc);
  if (d == docs.end()) return false;
  const auto pending = toApply.find(doc);
  if (pending != toApply.end() && pending->second.rev == rev) {
    d->second.localPosition = pending->second.position;
    d->second.positionWriteId = pending->second.writeId;
  } else if (candidateValid(doc, rev)) {
    d->second.localPosition = candidate->position;
    d->second.positionWriteId = candidate->writeId;
  } else {
    return false;
  }
  d->second.positionRev = rev;
  dropQueuedPositions(doc, d->second);
  toApply.erase(doc);
  if (candidate && candidate->doc == doc) candidate.reset();
  return true;
}

bool ReaderHubClient::stayHere(const std::string& doc, const int64_t rev, const Position& here) {
  if (!candidateValid(doc, rev)) return false;
  DocState& d = docs.find(doc)->second;
  dropQueuedPositions(doc, d);
  d.positionRev = rev;
  d.positionWriteId = candidate->writeId;
  d.localPosition.reset();  // queued even when the page has not changed
  candidate.reset();
  queueSetPosition(doc, here);
  return true;
}

// The offset a position points to in this file, or nullopt with an error line ending with `fate`.
static std::optional<Jump> mapPosition(const std::string& doc, const Position& position, const int spineCount,
                                       const CountVisible countVisible, void* const countCtx, const char* fate,
                                       const char* from = "from another device") {
  if (position.spine < 0 || position.spine >= spineCount) {
    LOG_ERR("RHUB", "%s: position %s not mappable, spine %d of %d, %s", doc.c_str(), from, position.spine, spineCount,
            fate);
    return std::nullopt;
  }
  const auto total = countVisible(countCtx, position.spine);
  if (!total) {
    LOG_ERR("RHUB", "%s: position %s not mappable, spine %d not counted, %s", doc.c_str(), from, position.spine, fate);
    return std::nullopt;
  }
  const Jump jump{position.spine, offsetFromFraction(position.fraction, *total)};
  LOG_INF("RHUB", "%s: position %s: spine %d, fraction %.4f -> offset %u of %u", doc.c_str(), from, jump.spine,
          position.fraction, unsigned(jump.offset), unsigned(*total));
  return jump;
}

std::optional<PendingJump> ReaderHubClient::jumpToApply(const std::string& doc, const std::string& version,
                                                        const int spineCount, const CountVisible countVisible,
                                                        void* const countCtx) const {
  const auto it = toApply.find(doc);
  // Written for another version: applied once that version is downloaded and opened.
  if (it == toApply.end() || it->second.position.file != version) return std::nullopt;
  const auto jump = mapPosition(doc, it->second.position, spineCount, countVisible, countCtx, "left pending");
  if (!jump) return std::nullopt;
  return PendingJump{*jump, it->second.rev};
}

std::optional<PendingJump> ReaderHubClient::jumpToLastRead(const std::string& doc, const int spineCount,
                                                           const CountVisible countVisible,
                                                           void* const countCtx) const {
  const auto it = docs.find(doc);
  if (it == docs.end() || !it->second.localPosition) return std::nullopt;
  const auto jump = mapPosition(doc, *it->second.localPosition, spineCount, countVisible, countCtx,
                                "opened at the start", "read here");
  if (!jump) return std::nullopt;
  return PendingJump{*jump, 0};
}

std::optional<PendingJump> ReaderHubClient::candidateJump(const std::string& doc, const std::string& version,
                                                          const int spineCount, const CountVisible countVisible,
                                                          void* const countCtx) {
  if (!candidate || candidate->position.file != version || !candidateValid(doc, candidate->rev)) return std::nullopt;
  const auto jump = mapPosition(doc, candidate->position, spineCount, countVisible, countCtx, "forgotten");
  if (!jump) {
    candidate.reset();
    return std::nullopt;
  }
  return PendingJump{*jump, candidate->rev};
}

void ReaderHubClient::adoptProtected(const std::string& doc, const std::string& file, const AdoptedState& s,
                                     const std::vector<std::string>& sentIds, const bool marked) {
  const auto it = docs.find(doc);
  if (it == docs.end()) return;
  DocState& d = it->second;
  if (s.cycle != d.cycle || !d.pendingCycleToken.empty()) return;
  const bool theirs = startedElsewhere(d, s);
  const bool readLost = !marked && isReadLost(d, s);
  if (std::none_of(queue.begin(), queue.end(), [&](const Update& u) { return u.documentId == doc && isStatus(u); })) {
    d.status = s.status;
  }
  if (readLost) resendRead(doc);
  // The open book's page, queued when it closes, must not pass for current either.
  if (isRestored(d, s)) {
    resendAfterRestore(doc, d, s, theirs);
    return;
  }

  const auto h = held.find(doc);
  const bool sameFile = h != held.end() && h->second == file && s.position.file == file;
  // A page sent in this sync, or the one a queued page follows, is ours even though lastWriteId has moved on.
  const bool followed = std::any_of(queue.begin(), queue.end(), [&](const Update& u) {
    return u.documentId == doc && u.kind == Update::SetPosition && !u.prevWriteId.empty() &&
           u.prevWriteId == s.positionWriteId;
  });
  const bool ownWrite = followed || (!d.lastWriteId.empty() && s.positionWriteId == d.lastWriteId) ||
                        std::find(sentIds.begin(), sentIds.end(), s.positionWriteId) != sentIds.end();
  if (s.positionRev <= d.positionRev || !sameFile || ownWrite) return;
  candidate = Candidate{doc, s.position, s.positionRev, s.positionWriteId};
  LOG_INF("RHUB", "%s: newer position from another device (rev %lld): spine %d fraction %.4f, here %d %.4f",
          doc.c_str(), static_cast<long long>(s.positionRev), s.position.spine, s.position.fraction,
          d.localPosition ? d.localPosition->spine : -1, d.localPosition ? d.localPosition->fraction : 0.0);
}

// The server applied or absorbed every update it was sent, except after a restore to an earlier cycle: it refused the
// marks of a cycle it has not reached, and what cites their tokens. Those stay, under new ids: it ignores the old ones.
// An unread citing a refused token is absorbed: the earlier cycle answered for its own token must not be adopted.
// An unread never taken, in a cycle the server has reached since, is not sent again: it would open one more cycle and
// erase what was read elsewhere. It joins the server's cycle, and a read mark made here after it is sent there. Not the
// pages queued: they may be older than what was done elsewhere.
void ReaderHubClient::dropAnswered(ManifestReader& reply, const std::vector<std::string>& sentIds) {
  const auto& documents = reply.manifest.documents;
  std::map<std::string, std::string> renamed;
  std::set<std::string> refusedTokens;
  std::set<std::string> joinedTokens;
  const auto join = [&](const std::string& doc, const std::string& token, const int serverCycle) {
    joinedTokens.insert(token);
    reply.tokens[token] = serverCycle;
    const auto d = docs.find(doc);
    if (d == docs.end()) return;
    // The server's position is to be applied, even at the revision adopted before the unread.
    d->second.positionRev = 0;
    d->second.positionWriteId.reset();
    for (Update& u : queue) {
      if (u.documentId == doc) u.baseRev = 0;
    }
  };
  // A token no queued unread carries will never be answered: saved by a firmware that dropped its refused unread.
  for (size_t i = 0; i < documents.size(); i++) {
    const auto d = docs.find(documents[i].id);
    if (d == docs.end() || d->second.pendingCycleToken.empty()) continue;
    const std::string& token = d->second.pendingCycleToken;
    if (reply.tokens.count(token) ||
        std::any_of(queue.begin(), queue.end(), [&](const Update& u) { return u.newCycleToken == token; })) {
      continue;
    }
    LOG_INF("RHUB", "%s: unread unknown to the server, its cycle %d joined", d->first.c_str(), reply.states[i].cycle);
    join(d->first, token, reply.states[i].cycle);
  }
  for (auto it = queue.begin(); it != queue.end();) {
    Update& u = *it;
    const auto doc =
        std::find_if(documents.begin(), documents.end(), [&](const Document& d) { return d.id == u.documentId; });
    const bool sent = std::find(sentIds.begin(), sentIds.end(), u.id) != sentIds.end();
    bool refused = refusedTokens.count(u.cycleToken) > 0;
    if (isStatus(u) && u.cycleToken.empty() && doc != documents.end()) {
      const int serverCycle = reply.states[doc - documents.begin()].cycle;
      // The server answers the token of every unread it took, now or before. The cycle alone is not enough: another
      // device may have reached ours since a refusal whose reply was lost.
      if (sent && u.cycle <= serverCycle && u.kind == Update::MarkUnread && !reply.tokens.count(u.newCycleToken)) {
        LOG_INF("RHUB", "%s: unread unknown to the server, its cycle %d joined", u.documentId.c_str(), serverCycle);
        join(u.documentId, u.newCycleToken, serverCycle);
        it = queue.erase(it);
        continue;
      }
      refused = u.cycle > serverCycle;
      u.cycle = std::min(u.cycle, serverCycle);
    }
    if (joinedTokens.count(u.cycleToken)) {
      if (u.kind == Update::SetPosition) {
        it = queue.erase(it);
        continue;
      }
      // A later unread replaces the read mark.
      refused = u.kind == Update::MarkRead && std::none_of(std::next(it), queue.end(), [&](const Update& next) {
                  return next.documentId == u.documentId && next.kind == Update::MarkUnread;
                });
    }
    const auto previous = renamed.find(u.prevWriteId);
    if (previous != renamed.end()) u.prevWriteId = previous->second;

    if (sent) {
      if (!refused) {
        it = queue.erase(it);
        continue;
      }
      LOG_INF("RHUB", "%s: update refused by a restored server, sent again", u.documentId.c_str());
      const std::string id = newId(rngCtx);
      const auto d = docs.find(u.documentId);
      if (d != docs.end() && d->second.lastWriteId == u.id) d->second.lastWriteId = id;
      renamed[u.id] = id;
      u.id = id;
      u.sent = false;
      if (u.kind == Update::MarkUnread) {
        refusedTokens.insert(u.newCycleToken);
        reply.tokens.erase(u.newCycleToken);
      }
    }
    ++it;
  }
}

ApplyResult ReaderHubClient::applyReply(ManifestReader& reply, const std::vector<std::string>& sentIds,
                                        const std::set<std::string>& protectedDocs) {
  ApplyResult result;
  if (!reply.accepted()) return result;
  result.accepted = true;
  candidate.reset();

  // Documents with a mark made here that this reply may answer: their status there is not a loss.
  std::set<std::string> marked;
  for (const Update& u : queue) {
    if (isStatus(u)) marked.insert(u.documentId);
  }
  dropAnswered(reply, sentIds);
  // A save the reply answers is done, accepted or refused; one queued since stays.
  saves.erase(std::remove_if(saves.begin(), saves.end(),
                             [&](const SaveRequest& s) {
                               return std::any_of(reply.saves.begin(), reply.saves.end(),
                                                  [&](const SaveResult& r) { return r.id == s.id; });
                             }),
              saves.end());
  for (SaveResult& r : reply.saves) {
    if (!r.ok) result.refused.push_back(std::move(r));
  }
  // Numbered cycles: queued updates cite the number, and our own unread is not a newer cycle.
  const auto& tokens = reply.tokens;
  for (Update& u : queue) {
    const auto t = tokens.find(u.cycleToken);
    if (!u.cycleToken.empty() && t != tokens.end()) {
      u.cycle = t->second;
      u.cycleToken.clear();
    }
  }
  for (auto& [id, d] : docs) {
    const auto t = tokens.find(d.pendingCycleToken);
    if (!d.pendingCycleToken.empty() && t != tokens.end()) {
      d.cycle = t->second;
      // The reply may not list an open document: the status of the cycle before must not stay.
      d.status = "unread";
      d.pendingCycleToken.clear();
    }
  }

  const auto& documents = reply.manifest.documents;
  for (size_t i = 0; i < documents.size(); i++) {
    const std::string& id = documents[i].id;
    const std::string& file = documents[i].file;
    if (protectedDocs.count(id)) {
      // The position, its revision and the base are the reader's until the book closes.
      adoptProtected(id, file, reply.states[i], sentIds, marked.count(id) > 0);
      continue;
    }
    const auto h = held.find(id);
    if (h == held.end() || h->second != file) result.downloads.emplace_back(id, file);

    const AdoptedState& s = reply.states[i];
    DocState& d = docs[id];
    bool statusQueued = false, positionQueued = false, unreadQueued = false;
    for (const Update& u : queue) {
      if (u.documentId != id) continue;
      (isStatus(u) ? statusQueued : positionQueued) = true;
      if (u.kind == Update::MarkUnread) unreadQueued = true;
    }

    const bool restored = isRestored(d, s);
    const bool theirs = !statusQueued && startedElsewhere(d, s);
    const bool readLost = !marked.count(id) && isReadLost(d, s);
    bool ours = false;
    // Before d.cycle is adopted: an earlier cycle there changes how ours is sent.
    if (restored) ours = resendAfterRestore(id, d, s, theirs);

    if (!statusQueued) {
      if (s.cycle > d.cycle) d.localPosition.reset();
      d.cycle = s.cycle;
      d.status = s.status;
    } else {
      d.cycle = std::min(d.cycle, s.cycle);
    }
    if (readLost) resendRead(id);

    const bool ownWrite = !d.lastWriteId.empty() && s.positionWriteId == d.lastWriteId;
    // CrossPoint keeps its progress per file path: it stands for the server's position only in the
    // file the manifest names, once any position pending there was applied. Revision 0: never written.
    const bool nativeHere = h != held.end() && h->second == file && !toApply.count(id);
    if (restored) {
      // With nothing of ours to send, the restored server's position is the one to read from.
      if (!ours && !unreadQueued && s.positionRev > 0) {
        toApply[id] = PendingPosition{s.position, s.positionRev, s.positionWriteId};
      }
    } else if (s.positionRev == 0 ||
               (nativeHere && (ownWrite || (!positionQueued && s.positionRev == d.positionRev)))) {
      d.positionRev = s.positionRev;
      d.positionWriteId = s.positionWriteId;
      toApply.erase(id);
    } else if (!positionQueued && !unreadQueued) {
      // Written elsewhere: the base advances once the position is applied (positionLanded). A queued unread
      // restarts the position, so the server's, even our own write sent before it, is already stale.
      toApply[id] = PendingPosition{s.position, s.positionRev, s.positionWriteId};
    }
  }

  // Documents no longer listed: their files go, their state too, except protected ones.
  std::vector<const std::string*> listedIds;
  listedIds.reserve(documents.size());
  for (const Document& doc : documents) listedIds.push_back(&doc.id);
  const auto less = [](const std::string* a, const std::string* b) { return *a < *b; };
  std::sort(listedIds.begin(), listedIds.end(), less);
  const auto listed = [&](const std::string& id) {
    return std::binary_search(listedIds.begin(), listedIds.end(), &id, less);
  };
  for (const auto& [id, version] : held) {
    if (!protectedDocs.count(id) && !listed(id)) result.deletes.push_back(id);
  }
  for (auto it = docs.begin(); it != docs.end();) {
    if (protectedDocs.count(it->first) || listed(it->first)) {
      ++it;
      continue;
    }
    toApply.erase(it->first);
    it = docs.erase(it);
  }
  manifest = std::move(reply.manifest);
  return result;
}

}  // namespace readerhub
