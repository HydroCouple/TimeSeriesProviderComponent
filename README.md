# TimeSeriesProviderComponent

A HydroCouple component that reads time series from files and hands them to
other components on a clock: the weather at a station, the shade on every
reach of a river, the radiation on every cell of a mesh. It knows no model.
Any component that takes one value per element through the HydroCouple
interfaces can use it.

This is a beta version, 0.1.0-beta.1. It reads tables, CE-QUAL-W2 and SWMM time
series files, and NetCDF files that follow the CF conventions, on a UGRID mesh or
not.

## Documentation

The guide is at **[www.hydrocouple.org/TimeSeriesProviderComponent](https://www.hydrocouple.org/TimeSeriesProviderComponent/)**:

- [Getting started](https://www.hydrocouple.org/TimeSeriesProviderComponent/getting_started.html): install it and hand out a station's weather
  from Python
- [Files it reads](https://www.hydrocouple.org/TimeSeriesProviderComponent/file_layouts.html)
- [Outputs and arguments](https://www.hydrocouple.org/TimeSeriesProviderComponent/reference.html)
- [Limits](https://www.hydrocouple.org/TimeSeriesProviderComponent/limits.html)
- [Building from source](https://www.hydrocouple.org/TimeSeriesProviderComponent/building.html)

Its pages are in `docs/pages` in this repository.

## Install

Download the file for your system, Linux or macOS, from the
[releases](https://github.com/HydroCouple/TimeSeriesProviderComponent/releases) and unpack it
into a folder of its own. There is none for Windows yet. A HydroCouple host loads the
plug-in from that folder.

## Take part

Read [CONTRIBUTING.md](CONTRIBUTING.md) and the [Code of Conduct](CODE_OF_CONDUCT.md).
Contributors sign the [Contributor License Agreement](CLA.md). Report security
problems as [SECURITY.md](SECURITY.md) says. The component sends nothing to anyone,
see [PRIVACY.md](PRIVACY.md). To cite it, use [CITATION.cff](CITATION.cff).

## License

MIT. See [LICENSE](LICENSE), and [NOTICE](NOTICE) for the libraries in a release file.
