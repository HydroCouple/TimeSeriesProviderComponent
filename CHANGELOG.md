# Changelog

What changed for users. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
the versions [Semantic Versioning](https://semver.org).

## [Unreleased]

## [0.1.0-beta.1] - 2027-01-01

The first public version. Files for Linux and macOS, on Intel and ARM processors.
Built with HydroCoupleSDK 2.0.0-beta.2. The guide is at
<https://www.hydrocouple.org/TimeSeriesProviderComponent/>.

It replaces the component of the same name from 2018 for HydroCouple 1, now at
[TimeSeriesProviderComponent-legacy](https://github.com/HydroCouple/TimeSeriesProviderComponent-legacy).
The two share no code, and projects made with the old one do not open with this one.

### What it does

- Reads CSV and text tables, CE-QUAL-W2 and SWMM time series files, and NetCDF files
  that follow the CF conventions, on a UGRID mesh or not.
- Gives one value per element at each time step, in the unit you ask for.
- Fills gaps or holds the first and last values only where you allow it. Otherwise it
  stops and names the file, the element and the time.

### Known limits

- No file for Windows.
- No grids over latitude and longitude, no values on the layers of a mesh, and no web
  services.
