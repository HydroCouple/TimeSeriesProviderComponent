# TimeSeriesProviderComponent

A HydroCouple component that reads time series from files and hands them to
other components on a clock: the weather at a station, the shade on every
reach of a river, the radiation on every cell of a mesh. It knows no model.
Any component that takes one value per element through the HydroCouple
interfaces can use it.

This is a beta version, 0.1.0-beta.1. It reads tables, CE-QUAL-W2 and SWMM time
series files, and NetCDF files that follow the CF conventions, on a UGRID mesh or
not.

## How a run goes

1. **Initialize.** The component opens the files and makes an output for each
   series. Tables are read whole. Of a NetCDF file it reads only what the file
   holds and its times.
2. **Prepare.** The outputs hold the values of `start_time`. They hold them from
   step 1 on, for a host that prepares the component that reads them first.
3. **Step.** Each update moves one `time_step` on. NetCDF values are read at
   the time they are needed, so a file may be larger than the memory.

Give it the same start and time step as the component it feeds, so that the two
stand at the same time.

At a time the file holds, an output has the file's value, unchanged. Between two
times it follows a straight line, or keeps the earlier value.

## The files

| File | Endings | Layout |
| --- | --- | --- |
| Table | `.csv`, `.txt` | The time, then the values, set apart by commas or tabs. The first line may name the columns. Lines that begin with `#` or `;` are skipped |
| CE-QUAL-W2 | `.npt` | Three lines of heading, then columns of 8 characters: the day number and the values. Values may run into each other, as the model's own files have them |
| SWMM | `.dat` | Date, time and value. A line without a date has that of the line before |
| NetCDF | `.nc` | Every variable over time, or over time and one more dimension, in either order. Packed and missing values are understood |

Times read as `2001-09-01 06:30`, `2001-09-01T06:30:00Z` or `09/01/2001 06:30`
(month first). A time with "PM" or with an offset from universal time is refused:
skipping either would move the series. NetCDF times may count days, hours,
minutes or seconds since any date, in the calendar of today.

Tables that count days need `day_one`, the date of day 1. For CE-QUAL-W2 that is
the first of January of the model's first year.

**One column per element.** With `columns` = `elements` a table is one output,
named after the file, and its columns are the elements. Use this for a value on
every reach of a river. Otherwise each column is an output of its own.

**On a mesh.** A NetCDF variable with the UGRID attributes `mesh` and `location`
gives an output that carries the faces, edges or nodes it is on, so that a host
can draw it. Reaches keep the names the file gives them (`edge_id`) and their
courses. This is the layout in which TerrainRadiationComponent writes its
results, so radiation worked out ahead can be read back for the models.

## What is handed out

Without `fields`, everything the files offer becomes an output. What cannot be
used is named in the message when the run starts, with the reason.

With `fields`, only what it lists. Each row has five cells; the last three may
stay empty.

| Cell | Meaning | Example |
| --- | --- | --- |
| Output | ID of the output | `wind` |
| Name in the file | The same as the ID when empty. `file:name` where two files share a name | `page:WIND` |
| Unit | Unit of the output | `m/s` |
| Factor | Multiplies the file's values | `0.2778` |
| Number to add | Added after the factor | `0` |

A table does not say what its units are, so give them here, or the output is a
plain number. A NetCDF file does say; its values are then turned into the unit
you ask for, kelvin into `degC` for example. A factor or a number to add replaces
that.

Units read as `W/m2`, `W m-2`, `m3 s-1`, `MJ/m^2/day`, `degC`, `%`. A unit that is
not known is refused and not guessed.

## Arguments

| Argument | Default | Meaning |
| --- | --- | --- |
| `source` | | The files, one or more |
| `source_format` | `auto` | `csv`, `w2`, `swmm` or `netcdf`; `auto` goes by the ending |
| `columns` | `quantities` | What the columns of a table are: `quantities`, or the `elements` of one |
| `fields` | | What to hand out, see above |
| `day_one` | | The date of day number 1 |
| `time_shift` | 0 | Seconds added to the files' times, when a file's clock is not the model's |
| `missing_value` | | A number that stands for a missing value, such as -9999 |
| `start_time`, `end_time` | | The run; when empty, the time that all series cover |
| `time_step` | | Seconds; when empty, the files' own step, if all times are the same step apart |
| `interpolation` | `linear` | Between two times: `linear`, or `previous` for the earlier value |
| `ends` | `refuse` | Outside the files' times: `refuse`, or `hold` the first and last values |
| `largest_gap` | | Seconds. Fills missing values across gaps up to this long, and treats lines further apart than this as a gap |
| `missing` | `refuse` | A value that stays missing: `refuse`, or `pass` it on as NaN |

Nothing is made up in silence. A time outside a file or a missing value stops the
run and names the file, the element and the time, unless you allow it with `ends`,
`largest_gap` or `missing`.

## Example

Weather for TerrainRadiationComponent: air temperature and humidity on every
reach of a river, and one wind series in km/h.

```json
{
  "source":  {"values": ["air_by_link.csv", "humidity_by_link.csv", "page_wind_kmh.dat"]},
  "columns": {"values": ["elements"]},
  "fields":  {"values": [
    ["air",      "air_by_link",      "degC", "",       ""],
    ["humidity", "humidity_by_link", "%",    "",       ""],
    ["wind",     "page_wind_kmh",    "m/s",  "0.27778", ""]
  ]},
  "start_time": {"values": ["2001-09-01 00:00"]},
  "end_time":   {"values": ["2001-10-01 00:00"]},
  "time_step":  {"values": [900]}
}
```

## What it does not do

- Grids over latitude and longitude, and values on the layers of a mesh, are left
  out and named. One cell cut out of a grid can be read.
- It does not move values from one mesh to another. The elements must be those of
  the model it feeds, in the same order or with the same names, whichever the
  model goes by.
- It gives the value at a time, not the mean over a time step.
- It reads files only, no web services.
- CE-QUAL-W2 files with many lines per date, such as the wind sheltering file, are
  refused. A table of segments in the same layout as a series, such as the shading
  file, cannot be told from a series and is read as one.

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

A host loads the plug-in from that folder. In Python, with `pip install hydrocouple==2.0.0b1`:

```python
from hydrocouple.loader import load
component, info, library = load("libtimeseriesprovider-component.so")
```

**One SDK release per process.** A program and all the components it loads share
one HydroCoupleSDK library. They must come from the same SDK release; this version
uses 2.0.0-beta.2. HydroCoupleComposer 2, the graphical host, has no release yet.

## Build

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

The component calls the NetCDF library inside the SDK, because a process may hold
only one copy.

`tests/data/make_fixtures.py` writes the NetCDF files the tests read.

## Take part

Read [CONTRIBUTING.md](CONTRIBUTING.md) and the [Code of Conduct](CODE_OF_CONDUCT.md).
Contributors sign the [Contributor License Agreement](CLA.md). Report security
problems as [SECURITY.md](SECURITY.md) says. The component sends nothing to anyone,
see [PRIVACY.md](PRIVACY.md). To cite it, use [CITATION.cff](CITATION.cff).

## License

MIT. See [LICENSE](LICENSE), and [NOTICE](NOTICE) for the libraries in a release file.
