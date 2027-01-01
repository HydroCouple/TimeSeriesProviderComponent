# Building from source {#building}

[TOC]

Needs CMake 3.24, a C++20 compiler, Python 3.10 and network access for the first
configure. `requirements.txt` names the exact releases: HydroCoupleSDK with its
headers, CMake, Ninja, and the Python host for the packing test.

```sh
python -m venv .venv && . .venv/bin/activate
pip install -r requirements.txt
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$(python -m hydrocouplesdk --prefix)"
cmake --build build
ctest --test-dir build
```

An SDK you built yourself works too, if it has NetCDF and is the same release:
give its folder as `CMAKE_PREFIX_PATH`. The build stops when the release differs.

The Python host loads a component only if a compiler of its own major version made
it. The pinned host needs Apple Clang 21 (Xcode 26.6) on macOS and GCC 14 on Linux.

## NetCDF

The component calls the NetCDF library inside the SDK, because a process may hold
only one copy.

## Tests

The tests load the plug-in as a host does. Every file they write goes to `tests/output/`.
`tests/data/make_fixtures.py` writes the NetCDF files the tests read.

## This site

The pages are in `docs/pages`. With [Doxygen](https://www.doxygen.nl) 1.17.0:

```sh
cd docs
doxygen Doxyfile
```

The site is then in `docs/html`. GitHub builds it on every pull request, stops at any warning,
and publishes it from `main`.
