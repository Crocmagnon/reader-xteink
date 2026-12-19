# Notes de bas de page en fenêtre (issue #62)

Issue : https://github.com/Crocmagnon/reader-xteink/issues/62. Référence : reader-kobo #84 / PR #85
(design `docs/plans/2026-12-19-footnote-popup-design.md` de reader-kobo, ses pièges et son « Plus tard »).

## Étapes

- [ ] Design (brainstorming) : `docs/superpowers/specs/2026-12-19-footnote-popup-design.md`, approuvé par Gabriel.
- [ ] Plan (`docs/superpowers/plans/`).
- [ ] Implémentation dans un worktree (`git wt-add`, branche `feat/62-footnote-popup`), PR brouillon vers `main`.
- [ ] Relecture indépendante, CI verte, essai de Gabriel sur la X4 Pro, merge.

**Next step** : réponse de Gabriel sur les images dans une note ; puis remplir la section « When the popup cannot open » du design (marqueur QUESTION FOR GABRIEL), puis publier le design en artifact (md2page) pour approbation.

**Decisions** :
- Design lancé par Gabriel le 2026-12-19.
- Approche 1 choisie par Gabriel le 2026-12-19 : fenêtre en bas de page, note extraite et mise en page à la demande (chemin du dictionnaire).
- Gabriel, 2026-12-19 : les images d'une note doivent fonctionner (cf. reader-kobo) ; autres échecs de la fenêtre (mémoire, note trop longue, fichier illisible) → court message à la place, plus un log.
- Specs et plans dans `docs/superpowers/` (convention du fork, garder le diff upstream petit).

**Blocked** : —

## Coordination

Session « Issue 60 et coordination avec session 62 » : sa correction part entièrement côté reader-hub, elle ne
touche plus aucun fichier de reader-xteink (message du 2026-12-19) ; voie libre, version du cache de section comprise.

## En cours

Rien. Builder check rendu et trié (design non commité, clone principal, `main`).

## Pour l'utilisateur, non lu

- Question posée : note avec image, (1) image dans la fenêtre, réduite à sa hauteur (recommandé : le moteur sait
  déjà afficher les images, pas d'écran à créer) ou (2) lien « Voir l'image » en plein écran comme reader-kobo (pas
  de visionneuse d'image de livre à réutiliser : écran à construire). Dans les deux cas la mise en page du
  dictionnaire n'est plus prise telle quelle (elle supprime les images) : son réglage est repris dans un fichier du fork.
- Choix faits sans lui, notés dans le design : la note passe en mémoire (16 Ko au plus) ; la touche Home garde les
  actions qu'il lui a configurées ; un appel de note ne monte et ne rétrécit qu'une fois.
