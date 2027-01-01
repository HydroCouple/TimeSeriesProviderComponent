# Getting started {#getting_started}

[TOC]

## Install

Download the file for your system from the
[releases](https://github.com/HydroCouple/TimeSeriesProviderComponent/releases)
and unpack it into a folder of its own. It holds the plug-in, the HydroCoupleSDK
library it was built against and the licenses. `SHA256SUMS` in the release has the
checksum.

| System | File name ends in |
|---|---|
| Linux, glibc 2.28 or newer | `linux-x86_64.zip`, `linux-arm64.zip` |
| macOS 11 or newer | `macos-arm64.zip`, `macos-x86_64.zip` |
| Windows | none yet |

The plug-in is `libtimeseriesprovider-component.so`, on macOS too. Keep it beside the
SDK library it came with.

**One SDK release per process.** A program and all the components it loads share
one HydroCoupleSDK library. They must come from the same SDK release; this version
uses 2.0.0-beta.2. HydroCoupleComposer 2, the graphical host, has no release yet.

## A first run

The example hands out four hours of a station's weather every half hour. Its files are in
[docs/examples/station_weather](https://github.com/HydroCouple/TimeSeriesProviderComponent/tree/main/docs/examples/station_weather).
The station's table has the wind in km/h:

\include{lineno} station_weather/station.csv

Run it with Python 3.10 or newer:

```sh
pip install hydrocouple==2.0.0b1
python run.py path/to/libtimeseriesprovider-component.so
```

It prints the air temperature in degC and the wind in m/s, from 6:00 to 10:00:

\include station_weather/expected.txt

At full hours these are the values of the file, turned into the unit asked for. Between them
they follow a straight line.

\include{lineno} station_weather/run.py

The same settings work in any HydroCouple host. Each argument takes its value as JSON, as the
program shows. In a coupled run you do not read the outputs yourself: you connect them to
another component's inputs, and give both the same start and time step.

## When it stops

Nothing is made up in silence. A time outside a file or a missing value stops the run and names
the file, the element and the time. To allow it, use `ends`, `largest_gap` or `missing`, see
[Outputs and arguments](reference.md).
