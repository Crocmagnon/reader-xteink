// Plays reader-hub's sync cases, shared with reader-kobo: $READER_HUB_REPO/dev/sync-cases, whose README is the format.
#include <ArduinoJson.h>
#include <gtest/gtest.h>

#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <string_view>

#include "ReplyJson.h"

using namespace readerhub;
using namespace readerhub::test;

namespace {

constexpr char DOC[] = "d";

bool has(JsonObjectConst o, const char* key) { return !o[key].isUnbound(); }

// ArduinoJson ignores an unknown field and turns a wrong type into a default value.
void onlyFields(JsonObjectConst o, std::initializer_list<std::string_view> known) {
  for (const JsonPairConst field : o) {
    const std::string_view key = field.key().c_str();
    EXPECT_TRUE(std::find(known.begin(), known.end(), key) != known.end()) << "unknown field " << key;
  }
}

template <typename T>
T get(JsonObjectConst o, const char* key) {
  EXPECT_TRUE(o[key].is<T>()) << key << ": missing, or of an unexpected type";
  return o[key].as<T>();
}

class Device {
 public:
  void play(JsonObjectConst step) {
    if (has(step, "sync")) {
      onlyFields(step, {"sync", "tokens"});
      sync(step);
    } else if (has(step, "lost")) {
      onlyFields(step, {"lost"});
      EXPECT_TRUE(get<bool>(step, "lost"));
      std::vector<std::string> sent;
      client.buildRequest(sent);
    } else if (has(step, "read")) {
      onlyFields(step, {"read", "as"});
      open();
      const std::string before = state().lastWriteId;
      client.queueSetPosition(DOC, Position{1, heldVersion(), 0, get<double>(step, "read"), true});
      const std::string name = get<std::string>(step, "as");
      if (state().lastWriteId != before) writes[name] = state().lastWriteId;
    } else if (has(step, "mark")) {
      onlyFields(step, {"mark", "as", "token"});
      mark(step);
    } else if (has(step, "expect")) {
      onlyFields(step, {"expect"});
      expect(get<JsonObjectConst>(step, "expect"));
    } else {
      ADD_FAILURE() << "unknown step";
    }
  }

 private:
  // A copy: looking must not create the entry in the client's maps.
  DocState state() const {
    const auto d = client.docs.find(DOC);
    return d == client.docs.end() ? DocState{} : d->second;
  }
  std::string heldVersion() const {
    const auto h = client.held.find(DOC);
    return h == client.held.end() ? "" : h->second;
  }

  // As the reader does: a position written elsewhere is applied when the document opens.
  void open() {
    const auto count = [](void*, int) -> std::optional<uint32_t> { return 10000; };
    const auto jump = client.jumpToApply(DOC, heldVersion(), 1, count, nullptr);
    if (jump) {
      EXPECT_TRUE(client.positionLanded(DOC, jump->rev));
    }
  }

  void sync(JsonObjectConst step) {
    const JsonObjectConst s = get<JsonObjectConst>(step, "sync");
    onlyFields(s, {"cycle", "status", "fraction", "rev", "write", "file"});
    const std::string file = has(s, "file") ? get<std::string>(s, "file") : "v1";
    const std::string write = get<std::string>(s, "write");
    const AdoptedState adopted{get<int>(s, "cycle"), get<std::string>(s, "status"),
                               Position{1, file, 0, get<double>(s, "fraction"), true}, get<int64_t>(s, "rev"),
                               writes.count(write) ? writes[write] : write};
    std::map<std::string, int> numbered;
    if (has(step, "tokens")) {
      for (const JsonPairConst t : get<JsonObjectConst>(step, "tokens")) {
        ASSERT_TRUE(tokens.count(t.key().c_str())) << "unknown token " << t.key().c_str();
        ASSERT_TRUE(t.value().is<int>()) << "token " << t.key().c_str() << ": not a cycle number";
        numbered[tokens[t.key().c_str()]] = t.value().as<int>();
      }
    }
    std::vector<std::string> sent;
    client.buildRequest(sent);
    ASSERT_TRUE(applyJson(client, reply({{DOC, adopted, file}}, numbered), sent).accepted);
    client.held[DOC] = file;
    if (client.status(DOC) != "unread") open();
  }

  void mark(JsonObjectConst step) {
    const std::string mark = get<std::string>(step, "mark");
    const std::string name = get<std::string>(step, "as");
    const size_t queued = client.queue.size();
    if (mark == "unread") {
      client.queueMarkUnread(DOC);
    } else if (mark == "read") {
      client.queueMarkRead(DOC);
    } else {
      FAIL() << "unknown mark " << mark;
    }
    const bool added = client.queue.size() > queued;
    if (added) writes[name] = client.queue.back().id;
    if (mark == "unread") {
      const std::string token = get<std::string>(step, "token");
      if (added) tokens[token] = client.queue.back().newCycleToken;
    } else {
      EXPECT_FALSE(has(step, "token")) << "only an unread has a token";
    }
  }

  // The real ID or token behind a name of the case; "" stays "", for none.
  static std::string named(const std::map<std::string, std::string>& names, const std::string& name) {
    if (name.empty()) return name;
    const auto it = names.find(name);
    EXPECT_NE(it, names.end()) << "no update or token named " << name;
    return it == names.end() ? name : it->second;
  }

  void expect(JsonObjectConst e) {
    onlyFields(e, {"queue", "position", "status"});
    const JsonArrayConst queue = get<JsonArrayConst>(e, "queue");
    EXPECT_EQ(client.queue.size(), queue.size()) << "updates waiting";
    for (size_t i = 0; i < std::min(client.queue.size(), queue.size()); i++) {
      SCOPED_TRACE("queue[" + std::to_string(i) + "]");
      EXPECT_TRUE(queue[i].is<JsonObjectConst>());
      expectUpdate(client.queue[i], queue[i].as<JsonObjectConst>());
    }
    if (has(e, "position")) {
      const std::optional<Position> here = state().localPosition;
      EXPECT_NEAR(here ? here->fraction : 0.0, get<double>(e, "position"), 1e-6) << "position";
    }
    if (has(e, "status")) {
      EXPECT_EQ(client.status(DOC), get<std::string>(e, "status"));
    }
  }

  void expectUpdate(const Update& u, JsonObjectConst e) {
    onlyFields(e,
               {"kind", "fraction", "file", "cycle", "cycle_token", "new_cycle_token", "base_rev", "prev_write", "as"});
    if (has(e, "kind")) {
      constexpr const char* KINDS[] = {"set_position", "mark_read", "mark_unread"};  // Update::Kind's order
      EXPECT_EQ(KINDS[u.kind], get<std::string>(e, "kind"));
    }
    if (has(e, "fraction") || has(e, "file")) {
      ASSERT_TRUE(u.position) << "the update has no position";
      if (has(e, "fraction")) {
        EXPECT_NEAR(u.position->fraction, get<double>(e, "fraction"), 1e-6);
      }
      if (has(e, "file")) {
        EXPECT_EQ(u.position->file, get<std::string>(e, "file"));
      }
    }
    if (has(e, "cycle")) {
      EXPECT_EQ(u.cycle, get<int>(e, "cycle"));
    }
    if (has(e, "cycle_token")) {
      EXPECT_EQ(u.cycleToken, named(tokens, get<std::string>(e, "cycle_token")));
    }
    if (has(e, "new_cycle_token")) {
      EXPECT_EQ(u.newCycleToken, named(tokens, get<std::string>(e, "new_cycle_token")));
    }
    if (has(e, "base_rev")) {
      EXPECT_EQ(u.baseRev, get<int64_t>(e, "base_rev"));
    }
    if (has(e, "prev_write")) {
      EXPECT_EQ(u.prevWriteId, named(writes, get<std::string>(e, "prev_write")));
    }
    if (has(e, "as")) {
      EXPECT_EQ(u.id, named(writes, get<std::string>(e, "as")));
    }
  }

  int ids = 0;
  ReaderHubClient client{[](void* n) { return "id-" + std::to_string(++*static_cast<int*>(n)); }, &ids};
  std::map<std::string, std::string> writes, tokens;  // the case's names -> update IDs, cycle tokens
};

void playCase(JsonObjectConst c) {
  onlyFields(c, {"name", "steps"});
  SCOPED_TRACE("case: " + get<std::string>(c, "name"));
  const JsonArrayConst steps = get<JsonArrayConst>(c, "steps");
  EXPECT_GT(steps.size(), 0u);
  Device device;
  int n = 0;
  for (const JsonVariantConst step : steps) {
    std::string json;
    serializeJson(step, json);
    SCOPED_TRACE("step " + std::to_string(++n) + ": " + json);
    ASSERT_TRUE(step.is<JsonObjectConst>());
    device.play(step.as<JsonObjectConst>());
  }
}

}  // namespace

TEST(SharedCases, Play) {
  const char* repo = std::getenv("READER_HUB_REPO");
  if (!repo || !*repo) GTEST_SKIP() << "READER_HUB_REPO is not set";
  const std::string path = std::string(repo) + "/dev/sync-cases/cases.json";
  std::ifstream file(path);
  ASSERT_TRUE(file) << "cannot open " << path;
  JsonDocument doc;
  const DeserializationError error = deserializeJson(doc, file);
  ASSERT_FALSE(error) << path << ": " << error.c_str();
  const JsonArrayConst cases = doc.as<JsonArrayConst>();
  ASSERT_GT(cases.size(), 0u) << "no case in " << path;
  for (const JsonVariantConst c : cases) {
    EXPECT_TRUE(c.is<JsonObjectConst>());
    playCase(c.as<JsonObjectConst>());
  }
}
