# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [x] Design : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel le 2026-12-19 (4584bad3).
- [ ] Plan : `docs/superpowers/plans/2026-12-19-footnote-popup-plan.md` (4 tâches, ses cases font foi), à faire relire par Gabriel.
- [ ] Implémentation sur la branche `feat/62-footnote-popup`, PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : relecture du plan par Gabriel (artifact) et choix du mode d'exécution (sous-agents recommandé) ; puis implémentation tâche 1.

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

- Plan à relire : lien de l'artifact dans la dernière réponse (titre « reader-xteink: docs/superpowers/plans/2026-12-19-footnote-popup-plan.md »).
  Question : exécution par sous-agents (un implémenteur Sonnet par tâche, une relecture par tâche, puis relecture
  de toute la branche ; recommandé) ou dans la session (moins cher, une seule relecture à la fin).
- Design approuvé : artifact https://claude.ai/artifact/PwYRJCMDvzeaNRXXoFLA86, à supprimer une fois la PR fusionnée.
