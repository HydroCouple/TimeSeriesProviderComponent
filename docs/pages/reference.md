# Outputs and arguments {#reference}

[TOC]

## What is handed out

Without `fields`, everything the files offer becomes an output. What cannot be
used is named in the message when the run starts, with the reason.

With `fields`, only what it lists. Each row has five cells; the last three may
stay empty.

| Cell | Meaning | Example |
| --- | --- | --- |
| Output | ID of the output | `wind` |
| Name in the file | The same as the ID when empty. Where two files share a name, the file's name and a colon go before it | `page:WIND` |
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
