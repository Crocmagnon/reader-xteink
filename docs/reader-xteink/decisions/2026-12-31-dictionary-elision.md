# The word behind a French elision

Date: 2026-12-31 · Status: accepted

## Context

"l'homme" was looked up in one piece and not found (#130). reader-kobo has the same rule
(Crocmagnon/reader-kobo#266).

## Decision

The whole word first, with either apostrophe; then, for a word starting with `l d j m t s n c qu jusqu lorsqu
puisqu quoiqu` and an apostrophe, what follows it. The book's language does not matter.

A word that starts with one of these gets no English stemming while it is whole: dropping `s` or `es` leaves "n’" or
"d’attaque", which have entries, so "es" and "attaque" would never be looked up.

## Rejected options

- Falling back to the glued word ("lhomme"): it finds a proper noun.
- French books only: no common English word starts like this ("don't", "it's" and "O'Brien" are not concerned),
  and the metadata language is often wrong or missing.

## Consequences

- Index headwords are compared with their apostrophes, so "l'homme" never matches "Lhomme".
- A foreign word of that shape that the dictionary lacks ("d'ye") is looked up without its start.
