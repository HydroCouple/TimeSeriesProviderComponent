# Security Policy

## Supported Versions

Fixes go into the latest release and the `main` branch. The component is in beta:
earlier versions get no fixes.

## Reporting a Vulnerability

**Please do not open a public issue for a security problem.** Use one of these
private channels, so that a fix can be ready before the problem is public:

1. **Preferred: a private report on GitHub**, in the
   [Security tab](https://github.com/HydroCouple/TimeSeriesProviderComponent/security/advisories/new) of this repository.
2. **Email** [support@hydrocouple.org](mailto:support@hydrocouple.org).

Please include, where possible:

- the version, commit or release file, and the operating system;
- the steps, and a small input file that shows the problem;
- what happened and what you expected;
- what an attacker could do with it, as you see it.

Leave private model data, passwords and personal information out of the report.

## What to Expect

- An answer within **5 business days**.
- A first assessment within **10 business days**.
- A fix or a plan within **30 days** after a serious problem is confirmed. Less
  serious ones go into the next release.
- The report and the fixed release are published together, with credit to the
  reporter unless they ask otherwise.

If you get no answer in time, please write again and contact the maintainer named
in [AUTHORS.md](AUTHORS.md).

## Scope

In scope:

- The component (`src/`): reading CSV, CE-QUAL-W2, SWMM and NetCDF files, which
  may come from untrusted sources.
- The build, package and release files: `CMakeLists.txt`, `requirements.txt`,
  `tools/` and `.github/`.

Out of scope here: defects in NetCDF or HDF5, which are inside the
HydroCoupleSDK library that a release carries. Report them to
[HydroCoupleSDK](https://github.com/HydroCouple/HydroCoupleSDK) or to the project
itself. If an input file reaches such a defect through this component, we want to
know.

## For Users

A component runs inside the host program with the rights of the user who started
it. Install components only from sources you trust, and compare a downloaded file
with the release's `SHA256SUMS`.
