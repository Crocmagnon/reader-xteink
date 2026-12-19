# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [x] Design : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel le 2026-12-19 (4584bad3).
- [x] Plan : `docs/superpowers/plans/2026-12-19-footnote-popup-plan.md` (4 tâches, ses cases font foi), accepté par Gabriel le 2026-12-19 (ed2cef37), exécution par sous-agents.
- [ ] Implémentation sur la branche `feat/62-footnote-popup`, PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : tâche 1 (balisage des notes, notes masquées, appels en exposant) : implémenteur Sonnet lancé ; puis relecture de tâche, tâches 2 à 4, relecture finale de la branche.

**Decisions** :
- Design lancé par Gabriel le 2026-12-19.
- Approche 1 choisie par Gabriel le 2026-12-19 : fenêtre en bas de page, note extraite et mise en page à la demande (chemin du dictionnaire).
- Gabriel, 2026-12-19 : les images d'une note doivent fonctionner (cf. reader-kobo) ; autres échecs de la fenêtre (mémoire, note trop longue, fichier illisible) → court message à la place, plus un log.
- Gabriel, 2026-12-19 : images d'une note affichées dans la fenêtre (option 1, « si plus facile »), pas de lien « Voir l'image ».
- Specs et plans dans `docs/superpowers/` (convention du fork, garder le diff upstream petit).

**Blocked** : —

Pre-flight (2026-12-19) :
| Tâches | Interface / fichier | Constat |
| --- | --- | --- |
| 1→2 | `NoteMarkup::isNote/isBacklink(const XML_Char**)` | cohérent |
| 2→4 | `extractNote`, `MAX_NOTE_BYTES`, statuts | cohérent |
| 3→4 | `buildNotePages`, `imageKey` | cohérent |
| 1,2 | `test/CMakeLists.txt` | partagé, séquentiel : ok |
| 1 | tests vs code | cohérent |
| 2 | tests vs pseudo-code | cohérent |
| 3 | test `ImageBasePathIsPerNote` | flou (Epub nul → pas de chemin) |
| 3 | copie de ~60 lignes de `DictHtmlPages.cpp` | duplication voulue par le design |
| 4 | tests vs code | cohérent |

Ruling: tâche 3, extraire `std::string noteImageBasePath(const std::string& cachePath, const std::string& imageKey)` et tester cette fonction — le test du plan est flou avec un Epub nul — coût si faux : un test de plus à réécrire.
Ruling: tâche 3, la duplication du réglage du dictionnaire est acceptée — le design interdit de modifier `DictHtmlPages.cpp` (diff upstream) — coût si faux : ~60 lignes à factoriser plus tard.

Branche `feat/62-footnote-popup` (clone principal, pas de worktree), poussée sur `origin`. La PR brouillon « feat: footnotes in a popup » vers `main` est ouverte par l'implémenteur de la tâche 1 (vérifier avec `gh pr list --head feat/62-footnote-popup`).

## Coordination

Session « Issue 60 et coordination avec session 62 » : sa correction part entièrement côté reader-hub, elle ne
touche plus aucun fichier de reader-xteink (message du 2026-12-19) ; voie libre, version du cache de section comprise.

## En cours

- Implémenteur Sonnet de la tâche 1 (sous-agent lancé le 2026-12-19, description « Implement Task 1: note markup »),
  BASE 46484242. Brief `.superpowers/sdd/2026-12-19-footnote-popup-plan/task-1-brief.md`, rapport attendu dans
  `task-1-report.md` du même dossier. À son retour : `bash <skill>/scripts/review-package <plan> 46484242 HEAD`, puis
  relecteur de tâche (`task-reviewer-prompt.md` du skill subagent-driven-development, modèle Opus ou Sonnet selon le
  diff) avec brief, rapport, package et les Global Constraints du plan ; boucle de correction selon
  `references/fix-loop.md` (corrections en commits séparés, par le même implémenteur via `SendMessage`). Puis tâches 2
  à 4 (`scripts/task-brief <plan> N`), un implémenteur à la fois, et la relecture finale de toute la branche
  (`references/final-review.md`, Opus, skill `relecture`, verdict avec SHA). Il ne modifie pas `state.md`.
  S'il a disparu : `ListAgents` ; s'il n'y est plus et n'a jamais rendu compte, lire `task-1-report.md` et `git log`,
  puis relancer la tâche 1 avec le même brief.

## Pour l'utilisateur, non lu

- Artifacts du design (https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86) et du plan (https://claude.ai/artifact/SuTJZsuKhXz3nCHGeQ9CCL) : proposer leur suppression une fois la PR fusionnée.
