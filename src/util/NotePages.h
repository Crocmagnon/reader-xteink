#pragma once

#include <Epub/Page.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class Epub;
class GfxRenderer;

enum class NotePagesStatus { Ok, LowMemory, LayoutFailed, Empty };

// Name of a status, for logs.
const char* notePagesStatusName(NotePagesStatus status);

// Prefix of the cached image files of one note, unique to `imageKey`.
std::string noteImageBasePath(const std::string& cachePath, const std::string& imageKey);

// Lays out `xhtml` (from extractNote) with the reader's text settings into pages of viewportWidth×viewportHeight.
// `xhtml` is released as soon as it is written to the parser's temp file.
// `epub` may be null (no images); `noteFileHref` is the note file's path inside the EPUB (images resolve against its
// directory); `imageKey` makes the cached image paths unique to this note.
NotePagesStatus buildNotePages(GfxRenderer& renderer, const std::shared_ptr<Epub>& epub, std::string&& xhtml,
                               const std::string& noteFileHref, const std::string& imageKey, uint16_t viewportWidth,
                               uint16_t viewportHeight, std::vector<std::unique_ptr<Page>>& pagesOut);
