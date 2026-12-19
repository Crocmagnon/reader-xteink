# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [ ] Design (brainstorming) : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel.
- [ ] Plan (`docs/superpowers/plans/`).
- [ ] Implémentation dans un worktree (`git wt-add`, branche `feat/62-footnote-popup`), PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : approbation du design par Gabriel (artifact https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86) ; puis plan avec `superpowers:writing-plans` dans `docs/superpowers/plans/`.

**Decisions** :
- Design lancé par Gabriel le 2026-12-19.
- Approche 1 choisie par Gabriel le 2026-12-19 : fenêtre en bas de page, note extraite et mise en page à la demande (chemin du dictionnaire).
- Gabriel, 2026-12-19 : les images d'une note doivent fonctionner (cf. reader-kobo) ; autres échecs de la fenêtre (mémoire, note trop longue, fichier illisible) → court message à la place, plus un log.
- Gabriel, 2026-12-19 : images d'une note affichées dans la fenêtre (option 1, « si plus facile »), pas de lien « Voir l'image ».
- Specs et plans dans `docs/superpowers/` (convention du fork, garder le diff upstream petit).

**Blocked** : —

Branche `feat/62-footnote-popup` (clone principal), poussée sur `origin`, pas encore de PR. Design commité en 4584bad3.

## Coordination

Session « Issue 60 et coordination avec session 62 » : sa correction part entièrement côté reader-hub, elle ne
touche plus aucun fichier de reader-xteink (message du 2026-12-19) ; voie libre, version du cache de section comprise.

## En cours

Rien. Builder check rendu et trié (design non commité, clone principal, `main`).

## Pour l'utilisateur, non lu

- Design à approuver : https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86. Choix faits sans lui, à vérifier en lisant :
  boutons Gauche/Droite dans la fenêtre (Droite ferme sur la dernière page), Home garde ses actions configurées,
  menu « Links and footnotes » ouvre aussi la fenêtre, appels de note en exposant (jamais doublé), note en mémoire
  limitée à 16 Ko, liens inertes dans la fenêtre, mise en page du dictionnaire recopiée dans un fichier du fork.
