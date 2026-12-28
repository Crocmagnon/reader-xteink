# Small images drawn with the text

Status: approved by Gabriel, 2026-12-28. Size: a small change, one PR.

## Why

Many novels separate scenes with a small picture ("La Huitième Couleur": 50x32 px, 77 times; "Fiers de Hache":
140x37 and 135x34 px, 139 times). On the X4 Pro every page holding one flashes, and its text loses its anti-aliasing.

`EpubReaderActivity::renderContents` treats any page with an image as an illustrated page. From the code, on a UC8279
panel (Gabriel's unit has one, variant 0x02, read from its boot log):

- the page is drawn with the photo waveform (`GrayscaleMode::Absolute`), after a B/W base, and on the first visit after
  an extra frame with an empty box;
- in that mode glyphs are drawn in plain B/W (`GfxRenderer::renderCharImpl`);
- the next page is forced to a cleaning refresh (`pagesUntilFullRefresh = 1`).

## Goal

A page whose images are all small turns like a text page: same waveform, same refresh cadence, anti-aliased text.

Not goals: a new setting; any change to pages with a larger image (articles, illustrated books, covers).

## Approaches

1. **Treat small images as text (chosen by Gabriel, 2026-12-28).** Automatic, small diff. The picture goes from four
   tones to three (black, one gray, white), as glyphs have.
2. A per-book setting. Predictable, but needs a screen, storage, and a choice for each book.
3. The existing Images > Black & White setting. No code, but global: it degrades the articles' images too.

## Design

- An image is small when its laid-out height is at most **64 px** (about 7 mm), whatever its width. One constant.
- `Page` gets `hasLargeImages()`, next to `hasImages()`: true when at least one image is taller than that. The height is
  already in the page file: no cache format change, books are not laid out again.
- `renderContents` picks the photo path from `hasLargeImages()` instead of `hasImages()`. One larger image on the page
  is enough to keep today's behaviour for the whole page.
- With text anti-aliasing on, small images go through the text's gray pass. With it off, there is no gray pass: they are
  dithered in B/W, as Images > Black & White does today.
- Images > Black & White, Placeholder and Suppress keep their behaviour.
- The other uses of `hasImages()` stay: separate gray plane passes, no prerender, clipping selection.

## Accepted

- Small icons and formulas in articles also get three tones.
- A page with a small image is still not prerendered, nor is the page after it, so turning to either may be a little
  slower than between text pages.

## Checks

- Reproducer first, in the emulator (`panel=uc8279-68`) with a generated EPUB: text, separator page, text, then a page
  with a large image. Before the change the separator page logs the photo waveform; after it, the one-pass text
  waveform, with no cleaning refresh on the next page. The large image page still logs the photo waveform.
- Host test of the 64 px limit (64 is small, 65 is not, one large among small ones). Screenshots with anti-aliasing on
  and off, and in night mode.
- On the X4 Pro, with Gabriel's agreement to flash: both novels, then a Miniflux or Readeck article with images. Works
  when separator pages no longer flash, their text is smooth, the picture is good enough, and article images look as
  before.

## Later

- Prerender pages with small images.
- Anti-aliased text next to large images.
- Offer the change upstream.
