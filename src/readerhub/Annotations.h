#pragma once
#include <string>

// Highlights and bookmarks are kept per file path, so each version of a document has its own.
namespace readerhub {

// Carries those of `old` over to `kept`, then removes that version's file. When they cannot be carried, `old` stays
// on the card to be tried again. A power cut at any point loses nothing, and running it again ends the job.
bool removeSupersededFile(const std::string& old, const std::string& kept);

}  // namespace readerhub
