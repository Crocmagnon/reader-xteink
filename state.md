# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [x] Design : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel le 2026-12-19 (4584bad3).
- [x] Plan : `docs/superpowers/plans/2026-12-19-footnote-popup-plan.md` (4 tâches, ses cases font foi), accepté par Gabriel le 2026-12-19 (ed2cef37), exécution par sous-agents.
- [ ] Implémentation sur la branche `feat/62-footnote-popup`, PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : relecture de la tâche 3 (mise en page de la note, commit 369a5f25) par un relecteur Opus ; puis tâche 4, relecture finale de la branche.

Tâche 3 : implémentée le 2026-12-19 (369a5f25), 1480/1480 tests hôte ; vrai `extractNote` → `buildNotePages` testé. Réserves : stubs de test ajoutés (`Storage.noteTempPath`, `Epub::getCachePath`, `SETTINGS.imageRendering`), chemin images (Epub non nul) sans test hôte.

Tâche 2 : correction 1/5 (6d32d2f5) re-relue par Opus le 2026-12-19 : les 4 constats ADDRESSED, aucun nouveau Critical/Important. Tâche 2 terminée.

Tâche 2 : implémentée le 2026-12-19 (92cc31d9), 1471/1471 tests hôte, ASan/UBSan propres. Réserves : erreur de parse avant la cible → `Unreadable` (cas non prévu par le plan) ; cppcheck non installé. « Stack smashing » sous `mise run shell` signalé par l'implémenteur : non reproduit ; sous nix, `ChapterHtmlSlimParserTest` existant ne compile pas non plus (`expat.h` introuvable), donc problème préexistant de l'environnement nix, pas de la tâche 2 ; la CI compile sur l'hôte (`ci.yml:225`).

Tâche 1 : implémentée le 2026-12-19 (f001e9bc), PR brouillon https://github.com/Crocmagnon/reader-xteink/pull/77, relecture Opus « Approved » sur f001e9bc, aucun Critical/Important. Implémenteur : cppcheck et build firmware non lancés (à faire avant la relecture finale).

Mineurs reportés à la relecture finale (elle trie ceux à corriger avant merge) :
- Tâche 1 : commentaire périmé `ChapterHtmlSlimParser.cpp:2230-2231` (« aside footnote rendered as normal content »).
- Tâche 1 : l'`id` de l'élément masqué lui-même reste enregistré comme ancre (seuls les descendants sont ignorés) ; sans effet pour la fonction, consomme `MAX_ANCHORS_PER_CHAPTER`.
- Tâche 1 : aucun test ne vérifie que le texte après une note masquée s'affiche (`<p>After</p>`), ni après `footnotes` imbriqué.
- Tâche 1 : bloc « début de saut » copié une 3e fois (défendable : diff upstream minimal).
- Tâche 1 : l'exposant d'un appel de note dépend de la branche lien (`javascript:`, href trop long → pas d'exposant ; `<sub><a noteref>` → exposant) : à mettre dans « Plus tard ».
- Tâche 2 : erreur de parse après `</html>` (déchets en fin de fichier tolérés par le parseur) → devrait donner `IdNotFound`, pas `Unreadable`.
- Tâche 2 : pas de sortie anticipée quand la cible est trouvée dans une capture déjà trop grosse.
- Tâche 2 : tests manquants : note à cheval sur une frontière de 1 Ko (sortie exacte), cap exactement à `maxBytes`, note imbriquée ; `contains(out, "1")` trivial.
- Tâche 2 : deux copies du switch d'échappement ; ajout octet par octet lent.
- Tâche 2 : `reserve` de ~16,4 Ko d'un bloc sans test de mémoire préalable : un échec fait planter (pas d'exceptions) au lieu du message court du design ; à couvrir par la barrière mémoire de la tâche 4 ou un test du plus gros bloc libre avant `reserve`.
- Tâche 2 : chemin d'erreur de lecture SD sans test (stub `HalFile` sans injection d'erreur).
- Tâche 2 : sans DOCTYPE à sous-ensemble externe (`<!DOCTYPE html>` EPUB3), `&nbsp;` est une erreur de parse → `Unreadable` (« Note indisponible ») ; vérifier ce que fait le parseur de chapitre dans ce cas : si lui l'accepte, c'est à corriger avant merge.
- Tâche 2 : une note imbriquée dans la note capturée garde son `epub:type`/`role` → masquée dans la fenêtre (« Plus tard »).
- Tâche 2 : entité HTML inconnue dans une valeur d'attribut perdue (comme le parseur de chapitre).
- Tâche 1 : drapeau `sup` idempotent, pas de champ de profondeur : accepté par le relecteur.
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
Ruling (2026-12-19) : tâche 2, la note extraite garde `epub:type="footnote"` et la tâche 3 la met en page avec `ChapterHtmlSlimParser`, qui la masque depuis la tâche 1 → fenêtre vide. L'extracteur retire `epub:type` et `role` de la balise de la note elle-même (code neuf, pas de drapeau dans le parseur upstream) ; marqueurs imbriqués dans la note → « Plus tard ». Coût si faux : une note imbriquée masquée dans la fenêtre. Tâche 3 : son test doit utiliser une vraie `aside epub:type="footnote"` passée par `extractNote`, pas une `aside` nue.
Ruling: tâche 3, la duplication du réglage du dictionnaire est acceptée — le design interdit de modifier `DictHtmlPages.cpp` (diff upstream) — coût si faux : ~60 lignes à factoriser plus tard.

Branche `feat/62-footnote-popup` (clone principal, pas de worktree), poussée sur `origin`. La PR brouillon « feat: footnotes in a popup » vers `main` est ouverte par l'implémenteur de la tâche 1 (vérifier avec `gh pr list --head feat/62-footnote-popup`).

## Coordination

Session « Issue 60 et coordination avec session 62 » : sa correction part entièrement côté reader-hub, elle ne
touche plus aucun fichier de reader-xteink (message du 2026-12-19) ; voie libre, version du cache de section comprise.

## En cours

- Relecteur Opus de la tâche 3 (sous-agent lancé le 2026-12-19, description « Review Task 3 (spec + quality) »), sur
  150e6632..369a5f25, paquet `.superpowers/sdd/2026-12-19-footnote-popup-plan/review-150e6632..369a5f25.diff`. À son
  retour : mineurs ajoutés à la liste ; Critical/Important → boucle `references/fix-loop.md` du skill
  subagent-driven-development (superpowers 7.0.2) : implémenteur de la tâche 3 (« Implement Task 3: note layout »)
  relancé via `SendMessage`, commits séparés, puis `review-package <plan> 369a5f25 HEAD` et `re-review-prompt.md`.
  Ensuite tâche 4 (`bash <skill>/scripts/task-brief <plan> 4`, gabarit `implementer-prompt.md`, implémenteur Sonnet
  qui committe et pousse ; lui signaler : barrière mémoire avant `extractNote` (le `reserve` de ~16 Ko), mineurs qui
  le concernent), sa relecture, puis cppcheck/build firmware par moi et relecture finale (`references/final-review.md`,
  Opus, skill `relecture`, verdict avec SHA, liste des mineurs). S'il a disparu sans rendre compte : relancer la
  relecture avec le même paquet.

## Pour l'utilisateur, non lu

- Artifacts du design (https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86) et du plan (https://claude.ai/artifact/SuTJZsuKhXz3nCHGeQ9CCL) : proposer leur suppression une fois la PR fusionnée.
