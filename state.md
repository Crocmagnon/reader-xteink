# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [x] Design : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel le 2026-12-19 (4584bad3).
- [x] Plan : `docs/superpowers/plans/2026-12-19-footnote-popup-plan.md` (4 tâches, ses cases font foi), accepté par Gabriel le 2026-12-19 (ed2cef37), exécution par sous-agents.
- [ ] Implémentation sur la branche `feat/62-footnote-popup`, PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : essai de Gabriel sur la X4 Pro (flashée le 2026-12-20 avec 9b71a615, sur son accord ; liste : https://github.com/Crocmagnon/reader-xteink/pull/77#issuecomment-7890402370 ; livre de test `dev/out/seed-footnotes/footnotes.epub` copié à la racine de la carte SD le 2026-12-20), puis merge selon `docs/reader-xteink/AGENTS.md` sur son ordre. CI verte sur 778691e1, relecture fusionnable sur 3fa74a66 (`state.md` seul depuis), PR prête.

Re-relecture Opus (2026-12-20) sur f7fa33de : **fusionnable**. B1, B2, log corrigés. Mineur rejeté : `LowHeapIsLowMemory` ne vérifie pas la suppression du fichier temporaire sur le nouveau chemin ; le code la fait, l'ajouter changerait la tête relue pour un gain faible. Cases du plan cochées (d58f0fb5).

Re-relecture Opus (2026-12-20, sur 3cdaf382) : I1-I4, M1-M7 et « Later » ADDRESSED ; deux nouveaux Important, merge refusé.
- B1 : `NoteExtractor.cpp:182` `xhtmlOut.assign(state.note)` copie la note pendant que le bloc de ~16,4 Ko est tenu ; sous `-fno-exceptions`, échec → `abort`. Correction : revenir au `swap`, déplacer le contrôle `MIN_NOTE_FREE_HEAP`/`MIN_NOTE_MAX_ALLOC` (`NotePages.cpp:497`) après l'écriture et la libération, retirer ou adapter `OutputIsNotPaddedToTheCap`. Pas de décision à prendre : à corriger.
- B2 : en mémoire basse, chapitre jamais ouvert (`<N>.html` absent), la décompression (48 Ko) échoue toujours → « Note unavailable » même pour un renvoi ordinaire (`EpubReaderActivity.cpp:3549-3570`). Proposé : sous `lowHeap` sans `<N>.html`, renvoyer `false` (saut sans classer).
- Mineur : `EpubReaderActivity.cpp:3584-3589` logue « low heap » pour `Unreadable` ; ajouter `noteExtractStatusName(extracted)`.
- Hors sujet : `showNotePopup` appelle `section->loadPage` après `unlock()` (`:3497`), schéma préexistant (`openFootnoteSelect`, `:748`).

Vague finale (2026-12-19/20) : 12 commits d4a02e71..3cdaf382 (I1-I4, M1-M7, « Later » du design). 1484/1484 tests hôte, sim-footnotes/smoke/boot et smoke-emu OK, build x4pro OK (RAM 34,8 %, flash 84,2 %). Log : `chap2.xhtml#c2: not a note link (NotANote)` puis saut. Réserves : en mémoire basse, la décompression passe encore avant la classification ; M5 (page nulle) et M6 sans test hôte.

Relecture finale (Opus, 2026-12-19, sur 312afe9c) : « avec corrections ». Important : I1 la note extraite garde 16,4 Ko pendant la mise en page (`swap` de la capacité réservée) ; I2 mémoire basse → lien ordinaire `fichier#id` affiche « Note indisponible » au lieu de sauter ; I3 le lien ordinaire du livre de test n'a pas de fragment, donc Review Focus 2 non couverte ; I4 (soupçonné) extraction et mise en page sans `RenderLock`. Mineurs avant merge : M1 commentaire périmé, M2 test du texte après une note masquée, M3 garde de rendu d'image dans la fenêtre ; pris aussi : M4 haptique avant le traitement, M5 section nulle, M6 `LowMemory`, M7 `sim-footnotes` via `mise run shell`. Le reste du tri va dans « Later » du design ; clos : ancre `id` de la note masquée (déjà enregistrée avant la PR), bloc de saut copié, `sup` idempotent, entité dans un attribut, `imageRendering` 3 → 0 (faux défaut).

Tâche 4 : correction 1/5 re-relue par Opus le 2026-12-19 sur f6fa3420 : les 4 points ADDRESSED, aucun nouveau Critical/Important. Les 4 tâches sont terminées.

Tâche 4, correction 1 (2026-12-19) : 9bf30285 (`footnotes.epub` hors de `dev/sd/`, `mise run sim-footnotes`), 5895f0b6 (décompression promue en `html/<N>.html`), 5aa61a04 (logs), f6fa3420 (`ReaderUtils::detectPageTurn`). smoke-emu, sim footnotes/smoke/boot OK, build x4pro OK, 1480 tests hôte. Home/Power/inclinaison non essayés au simulateur.

Tâche 4 : implémentée le 2026-12-19 (9a690c21), description de la PR #77 réécrite. Scénarios footnotes, smoke, boot OK (footnotes rouge puis vert) ; build x4pro OK (RAM 34,8 %, flash 84,2 %) ; 1480 tests hôte. Réserves : `dev/emu-steps/smoke.txt` touche la première entrée, désormais footnotes.epub (émulateur non lancé) ; note longue ~450 octets au lieu de ~2500 ; rafraîchissement plein écran ; fichier du spine non caché ré-extrait à chaque toucher ; rien sur matériel.
`&nbsp;` avec `<!DOCTYPE html>` : le chapitre lui-même ne s'ouvre pas (« undefined entity ») et la note donne « Note indisponible » : comportement cohérent et préexistant, le mineur correspondant de la tâche 2 est clos (pas de correction).

Tâche 3 : relecture Opus « Approved » sur 369a5f25 le 2026-12-19, aucun Critical/Important. Tâche 3 terminée.

Tâche 3 : implémentée le 2026-12-19 (369a5f25), 1480/1480 tests hôte ; vrai `extractNote` → `buildNotePages` testé. Réserves : stubs de test ajoutés (`Storage.noteTempPath`, `Epub::getCachePath`, `SETTINGS.imageRendering`), chemin images (Epub non nul) sans test hôte.

Tâche 2 : correction 1/5 (6d32d2f5) re-relue par Opus le 2026-12-19 : les 4 constats ADDRESSED, aucun nouveau Critical/Important. Tâche 2 terminée.

Tâche 2 : implémentée le 2026-12-19 (92cc31d9), 1471/1471 tests hôte, ASan/UBSan propres. Réserves : erreur de parse avant la cible → `Unreadable` (cas non prévu par le plan) ; cppcheck non installé. « Stack smashing » sous `mise run shell` signalé par l'implémenteur : non reproduit ; sous nix, `ChapterHtmlSlimParserTest` existant ne compile pas non plus (`expat.h` introuvable), donc problème préexistant de l'environnement nix, pas de la tâche 2 ; la CI compile sur l'hôte (`ci.yml:225`).

Tâche 1 : implémentée le 2026-12-19 (f001e9bc), PR brouillon https://github.com/Crocmagnon/reader-xteink/pull/77, relecture Opus « Approved » sur f001e9bc, aucun Critical/Important. Implémenteur : cppcheck et build firmware non lancés (à faire avant la relecture finale).


**Decisions** :
- Gabriel, 2026-12-20 (B2) : en mémoire basse sans `<N>.html`, on saute sans classer (une vraie note saute aussi dans ce seul cas, log `NOTE`).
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
Ruling (2026-12-19) : tâche 4, deux mineurs entrent dans la correction 1 : logs `NOTE` pour les liens web et sans fragment ; la fenêtre réutilise la détection de tour de page du lecteur (touche Home « page suivante » de la X4 Pro, Power, inclinaison). Coût si faux : un commit de plus.
Ruling (2026-12-19) : relecture finale I2, en mémoire basse l'extracteur classe la cible avec `maxBytes = 0` (pas de réserve de 16 Ko) : pas une note → saut, note → « Note indisponible ». Respecte l'anti-objectif du design (« un lien ordinaire saute toujours ») sans changer la décision de Gabriel sur les notes. Coût si faux : une passe de lecture de plus en mémoire basse.
Ruling (2026-12-19) : relecture finale, M4 à M7 pris dans la vague de corrections bien que mineurs (peu coûteux, touchent l'essai sur appareil). Coût si faux : quelques commits de plus.
Ruling: tâche 3, la duplication du réglage du dictionnaire est acceptée — le design interdit de modifier `DictHtmlPages.cpp` (diff upstream) — coût si faux : ~60 lignes à factoriser plus tard.

Branche `feat/62-footnote-popup` (clone principal, pas de worktree), poussée sur `origin`. La PR brouillon « feat: footnotes in a popup » vers `main` est ouverte par l'implémenteur de la tâche 1 (vérifier avec `gh pr list --head feat/62-footnote-popup`).

## Coordination

Session « Issue 60 et coordination avec session 62 » : sa correction part entièrement côté reader-hub, elle ne
touche plus aucun fichier de reader-xteink (message du 2026-12-19) ; voie libre, version du cache de section comprise.

## En cours

- Monitor série de la X4 Pro (lancé le 2026-12-20, 15 min, `MONITOR_SECONDS=900 mise run monitor`) vers `~/.cache/claude-tmp/claude-1000/s/903845060907/scratchpad/monitor.out` (aussi `dev/out/device/monitor.log`). À la fin ou à la demande : relever les lignes `NOTE`, `ERR`, plantages, et les confronter à la liste d'essais. Relance : la même commande.

## Pour l'utilisateur, non lu

- 2026-12-20 : relecture fusionnable sur 3fa74a66 (après correctif cppcheck, CI rouge depuis f6fa3420), CI verte, PR prête ; label `à tester` et liste des essais posés sur la PR #77 (https://github.com/Crocmagnon/reader-xteink/pull/77#issuecomment-7890402370).

- Rulings pris sans lui (coût si faux), à lui lister à la fin : ruling tâche 2 (extracteur retire `epub:type`/`role`
  de la note, sinon fenêtre vide) ; ruling tâche 3 (`noteImageBasePath` extrait et testé ; duplication de ~60 lignes
  du dictionnaire acceptée) ; ruling tâche 4 (logs + détection de tour de page du lecteur pris dans la correction) ;
  ruling final I2 (en mémoire basse, classification avec `maxBytes = 0` : lien ordinaire → saut, note → message) ;
  M4-M7 pris dans la vague finale.
- `&nbsp;` avec `<!DOCTYPE html>` (EPUB3) : le chapitre lui-même ne s'ouvre pas, comportement préexistant, non corrigé.
- Aucune approbation de merge, flash ou suppression donnée par Gabriel dans la conversation.
- Artifacts du design (https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86) et du plan (https://claude.ai/artifact/SuTJZsuKhXz3nCHGeQ9CCL) : proposer leur suppression une fois la PR fusionnée.
