# External Rename Checklist

This checklist covers maintainer actions that cannot be completed from inside the repository.

Target hosting platform: **Codeberg** (<https://codeberg.org/bstaeheli/garmin-endurain-importer>)

## Git hosting surfaces

- [x] Create the repository on Codeberg as `garmin-endurain-importer` under `bstaeheli`.
- [ ] Set the repository description to: `Docker-first, self-hosted Garmin-to-Endurain FIT importer. No Garmin Connect required.`
- [ ] Set repository topics: `garmin`, `endurain`, `docker`, `self-hosted`, `fit`, `import`, `fitness`.
- [ ] Push all branches and tags to the Codeberg remote.

## Release and package metadata

- [ ] Update release titles and release notes templates to use `Garmin to Endurain Importer`.
- [ ] Update any published container image names, labels, and registry descriptions that still use `fit-sync` or `PiFitSync`.

## Post-rename verification

- [ ] Re-run a repository-wide old-brand search after publishing release metadata changes.
- [ ] Confirm README and repository landing metadata all use the new identity.
- [ ] If a stale old-brand surface is found after release, ship a focused same-name hotfix rather than restoring aliases.