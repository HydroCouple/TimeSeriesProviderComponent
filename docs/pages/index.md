# Time Series Provider Component

A HydroCouple component that reads time series from files and hands them to other
components on a clock: the weather at a station, the shade on every reach of a river, the
radiation on every cell of a mesh. It knows no model. Any component that takes one value
per element through the HydroCouple interfaces can use it.

This is a beta version, 0.1.0-beta.1. It reads tables, CE-QUAL-W2 and SWMM time series
files, and NetCDF files that follow the CF conventions, on a UGRID mesh or not.

## Where to start

| Page | What it holds |
|---|---|
| [Getting started](getting_started.md) | Install the component and hand out a station's weather from Python |
| [Files it reads](file_layouts.md) | The layouts it reads, how times are read, and values on the elements of a mesh |
| [Outputs and arguments](reference.md) | What is handed out, units, every argument with its default, and an example |
| [Limits](limits.md) | What it does not do |
| [Building from source](building.md) | Requirements, build and tests |

The C++ classes are under *Namespaces* and *Classes*, with their sources.

## Elsewhere

- [Source, releases and issues](https://github.com/HydroCouple/TimeSeriesProviderComponent)
- [What changed in each version](https://github.com/HydroCouple/TimeSeriesProviderComponent/blob/main/CHANGELOG.md)
- [Terrain Radiation Component](https://www.hydrocouple.org/TerrainRadiationComponent/), which
  can take its weather from this one
- [HydroCoupleSDK](https://www.hydrocouple.org/HydroCoupleSDK/), which it is built with

MIT license.
