# Releasing

A release is a tag on `main`. GitHub then builds, tests and packs the component on
every system and makes the release.

1. Set the version in `CMakeLists.txt` (number and suffix), `CITATION.cff` (with the
   date), `docs/Doxyfile`, `docs/pages/index.md` and `README.md`. Give the entries
   under `[Unreleased]` in `CHANGELOG.md` the version and the date. That section
   becomes the text of the release.
2. Check the pinned releases in `requirements.txt`. `CMakeLists.txt` names the same
   HydroCoupleSDK release. A host and all its components must use one SDK release, so
   change it in step with the other HydroCouple components.
3. Merge to `main` and wait for the build to pass.
4. Tag and push: `git tag v0.0.0-beta.1`, then `git push origin v0.0.0-beta.1`.
5. Look at the release: one zip file per system, `hydrocouple-component.json` and
   `SHA256SUMS`.
6. Tell the [HydroCouple Registry](https://github.com/HydroCouple/hydrocouple.registry).
   It reads the manifest of a full release by itself. For a pre-release, copy
   `hydrocouple-component.json` of the release to `components/org.hydrocouple.components.timeseriesprovider.manifest.json`
   there in a pull request to `dev`. Delete that file with the first full release.
