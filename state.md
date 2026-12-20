# Release 2026.12.3 et doc de la release

Notes de bas de page (#62) : terminé, PR #77 fusionnée (96ed404c), artifacts du design et du plan supprimés le 2026-12-20.

## Étapes

- [x] Tag `xteink-2026.12.3` sur `origin/main` (59ff6bc6), poussé le 2026-12-20 sur l'ordre de Gabriel (« fais une release »).
- [ ] Workflow de release (run 50654637592) vert, release publiée avec `reader-xteink-2026.12.3-x4pro.bin` et `SHA256SUMS`.
- [ ] PR docs #78 (https://github.com/Crocmagnon/reader-xteink/pull/78, brouillon), branche `docs/release-tag-command` : la commande de tag de `docs/reader-xteink/AGENTS.md` donne `-m` (tags signés par `tag.gpgsign`, sinon « no tag message? »), comment choisir N et suivre le run. Relecture indépendante, puis merge (docs seules : pas d'essai).

**Next step** : résultat du run de release ; re-relecture de la PR #78 sur 995ff811 (1re relecture sur 74ca682e : 4 points, tous corrigés).

## En cours

- Relecteur Opus de la PR #78 (sous-agent « Review docs PR #78 release command », 2026-12-20, skill `relecture`). À son retour : corriger ce qui est dans le périmètre, PR prête, merge `--squash --match-head-commit` (docs seules : sans essai). Disparu : relancer avec le même brief.

- `gh run watch 50654637592 --exit-status` en tâche de fond. Rouge : lire `gh run view 50654637592 --log-failed`, supprimer le brouillon éventuel (`gh release delete xteink-2026.12.3 --yes`) avant de relancer. Relance de la surveillance : la même commande.

## Pour l'utilisateur, non lu

- Release 2026.12.3 lancée ; le dire quand elle est publiée.
