# Contributing to TimeSeriesProviderComponent

Thank you for your interest. This project follows the governance, versioning and
review rules of [HydroCouple](https://github.com/HydroCouple/HydroCouple/blob/HEAD/CONTRIBUTING.md).
This page has what is specific to this repository. Everyone who takes part follows
the [Code of Conduct](CODE_OF_CONDUCT.md).

## Before your first pull request

Sign the [Contributor License Agreement](CLA.md): post the sentence it gives as a
comment on your pull request, or send it by email. If you contribute for an
employer, the employer also signs the [Corporate CLA](CCLA.md). [PRIVACY.md](PRIVACY.md)
says what is kept about contributors.

Open an issue before a larger change, so that the approach is agreed before you
write it.

## Ground rules

**The component knows no model.** It sees other components only through the
HydroCouple interfaces. Code for one particular model belongs in that model.

**Nothing is made up in silence.** A value the file does not hold, a unit that is
not known or a time outside the file stops the run with a message that names the
file, the element and the time, unless the user allowed it with an argument. New
formats and options follow the same rule.

**Keep changes small.** Touch only what the change needs. Leave formatting and
unrelated code alone.

**Tests write where people can look.** Every file a test writes goes to
`tests/output/`, not to a temporary folder.

**Dependencies stay pinned.** `requirements.txt` and `CMakeLists.txt` name exact
releases. Changing one is a change of its own, with its reason in the pull request.

## Code

- C++20, built without warnings that the change adds.
- SI units inside the component.
- Doxygen comments on classes and functions, as in the files you edit.
- `// SPDX-License-Identifier: MIT` at the top of every source file.
- American spelling.

## Build and test

See [Building from source](docs/pages/building.md). Before you open a pull request:

```sh
cmake --build build
ctest --test-dir build --output-on-failure
```

GitHub runs the same tests on Linux and macOS, on Intel and ARM processors. Add
what a user will notice to [CHANGELOG.md](CHANGELOG.md) under `[Unreleased]`.

## Branches and releases

Pull requests go to `main`. Releases are tags on `main`; [RELEASING.md](RELEASING.md)
has the steps. Versions follow [Semantic Versioning](https://semver.org), with
`-beta.N` before a first stable release.

## Issues

Report bugs and wishes as [issues](https://github.com/HydroCouple/TimeSeriesProviderComponent/issues), with the version, the system and a
small example. Report security problems privately, see [SECURITY.md](SECURITY.md).
