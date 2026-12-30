#include "View.h"

namespace readerhub {
namespace {

int groupIndex(const Manifest& m, const std::string& id) {
  for (size_t i = 0; i < m.groups.size(); i++)
    if (m.groups[i].id == id) return int(i);
  return -1;
}

int libraryIndex(const Manifest& m, const std::string& id) {
  for (size_t i = 0; i < m.libraries.size(); i++)
    if (m.libraries[i].id == id) return int(i);
  return -1;
}

// Whether the manifest has a document in that view, downloaded or not.
bool lists(const Manifest& m, const View v) {
  for (const Document& d : m.documents) {
    for (const Rank& r : d.ranks) {
      if (r.library >= m.libraries.size()) continue;
      if (v.library >= 0 ? r.library == v.library
                         : v.group < 0 || groupIndex(m, m.libraries[r.library].group) == v.group)
        return true;
    }
  }
  return false;
}

}  // namespace

View resolveView(const Manifest& m, const std::string& group, const std::string& library) {
  View v;
  v.group = groupIndex(m, group);
  v.library = library == ALL_ID ? View::ALL : libraryIndex(m, library);
  if (v.library >= 0) v.group = groupIndex(m, m.libraries[v.library].group);
  if (m.libraries.empty()) return {};
  if (v.library == -1 && group.empty() && library.empty()) {
    v.library = 0;
    v.group = groupIndex(m, m.libraries[0].group);
  }
  if (v.library == -1) v.library = View::ALL;
  return v;
}

ViewIds restoreView(const ReaderHubClient& client, const ViewIds& remembered) {
  if (remembered == ViewIds{} || client.held.empty()) return remembered;
  const Manifest& m = client.manifest;
  View v = resolveView(m, remembered.group, remembered.library);
  if (v.library == -1) return remembered;
  if (v.library >= 0 && v.group >= 0 && !lists(m, v)) v.library = View::ALL;
  if (!lists(m, v)) v = {-1, View::ALL};
  if (!lists(m, v)) return remembered;
  return {v.group >= 0 ? m.groups[v.group].id : "", v.library >= 0 ? m.libraries[v.library].id : ALL_ID};
}

std::string formatViewIds(const ViewIds& ids) { return ids.group + "\n" + ids.library + "\n"; }

ViewIds parseViewIds(const std::string_view text) {
  const size_t first = text.find('\n');
  const size_t second = first == std::string_view::npos ? first : text.find('\n', first + 1);
  if (second == std::string_view::npos) return {};
  return {std::string(text.substr(0, first)), std::string(text.substr(first + 1, second - first - 1))};
}

}  // namespace readerhub
