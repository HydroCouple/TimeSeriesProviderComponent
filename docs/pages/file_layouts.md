# Files it reads {#file_layouts}

[TOC]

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

## Layouts

| File | Endings | Layout |
| --- | --- | --- |
| Table | `.csv`, `.txt` | The time, then the values, set apart by commas or tabs. The first line may name the columns. Lines that begin with `#` or `;` are skipped |
| CE-QUAL-W2 | `.npt` | Three lines of heading, then columns of 8 characters: the day number and the values. Values may run into each other, as the model's own files have them |
| SWMM | `.dat` | Date, time and value. A line without a date has that of the line before |
| NetCDF | `.nc` | Every variable over time, or over time and one more dimension, in either order. Packed and missing values are understood |

## Times

Times read as `2001-09-01 06:30`, `2001-09-01T06:30:00Z` or `09/01/2001 06:30`
(month first). A time with "PM" or with an offset from universal time is refused:
skipping either would move the series. NetCDF times may count days, hours,
minutes or seconds since any date, in the calendar of today.

Tables that count days need `day_one`, the date of day 1. For CE-QUAL-W2 that is
the first of January of the model's first year.

## One column per element

With `columns` = `elements` a table is one output,
named after the file, and its columns are the elements. Use this for a value on
every reach of a river. Otherwise each column is an output of its own.

## Values on a mesh

A NetCDF variable with the UGRID attributes `mesh` and `location`
gives an output that carries the faces, edges or nodes it is on, so that a host
can draw it. Reaches keep the names the file gives them (`edge_id`) and their
courses. This is the layout in which TerrainRadiationComponent writes its
results, so radiation worked out ahead can be read back for the models.
