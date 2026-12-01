#pragma once
#include <map>
#include <string>
#include <vector>

#include "ClientState.h"

namespace readerhub {

// Body of POST /api/v1/sync: {"updates":[...],"held":{document id: file version},"saves":[]}.
std::string encodeSyncRequest(const std::vector<Update>& updates, const std::map<std::string, std::string>& held);

}  // namespace readerhub
