#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Writes the NetCDF files the tests read, with netCDF4-python.

    python tests/data/make_fixtures.py

The component reads them through the SDK's NetCDF library, so the writer and
the reader share no code of ours. The values follow simple rules that the
tests repeat.
"""
from pathlib import Path

import netCDF4
import numpy as np

HERE = Path(__file__).resolve().parent


def create(name, kind="NETCDF4"):
    data = netCDF4.Dataset(HERE / name, "w", format=kind)
    return data


def clock(data, count, units, values, kind="f8", calendar=None, dimension="time"):
    data.createDimension(dimension, count)
    time = data.createVariable("time", kind, (dimension,))
    time.units = units
    if calendar:
        time.calendar = calendar
    time[:] = values
    return time


# Gauges with names, both orders of the dimensions, packed values, gaps.
d = create("gauges.nc", "NETCDF4_CLASSIC")
clock(d, 4, "hours since 2001-09-01 00:00:00", [0, 1, 2, 3])
d.createDimension("station", 2)
d.createDimension("letters", 8)
d.createDimension("level", 3)
name = d.createVariable("station_name", "S1", ("station", "letters"))
name.cf_role = "timeseries_id"
name[:] = netCDF4.stringtochar(np.array(["LF", "RM 33"], "S8"))
v = d.createVariable("water_temperature", "f4", ("time", "station"), fill_value=np.float32(1e20))
v.units = "K"
v[:] = [[280.0 + 2 * t + 10 * s for s in range(2)] for t in range(4)]
v = d.createVariable("stage", "i2", ("station", "time"), fill_value=np.int16(-1))
v.units = "cm"
v.scale_factor = 0.5
v.add_offset = 100.0
v.set_auto_maskandscale(False)
packed = np.array([[10 * s + t for t in range(4)] for s in range(2)], "i2")
packed[1, 2] = -1  # Missing: the second gauge at 02:00.
v[:] = packed
v = d.createVariable("profile", "f8", ("time", "station", "level"))
v[:] = 0.0
v = d.createVariable("remark", "S1", ("time", "letters"))
v[:] = netCDF4.stringtochar(np.array(["ok"] * 4, "S8"))
v = d.createVariable("bed", "f8", ("station",))
v[:] = [900.0, 800.0]
v = d.createVariable("odour", "f8", ("time",))
v.units = "strong"
v[:] = 1.0
d.close()

# One grid cell cut out of a larger file: whole seconds since 1970, a clock
# that is not called like its dimension, intervals, an offset from universal
# time, and a missing value given as a double in a file of floats.
d = create("cell.nc")
t = clock(d, 3, "seconds since 1970-01-01T00:00:00 -07:00", [999302400 + 3600 * k for k in range(3)], "i8", "proleptic_gregorian", "step")
t.bounds = "time_bounds"
d.createDimension("pair", 2)
d.createDimension("lat", 1)
d.createDimension("lon", 1)
b = d.createVariable("time_bounds", "f8", ("step", "pair"))
b[:] = 0.0
v = d.createVariable("wind", "f4", ("step", "lat", "lon"))
v.units = "km h-1"
v.missing_value = 1e20
v[:] = np.array([36.0, 1e20, 72.0], "f4").reshape(3, 1, 1)
v = d.createVariable("never_written", "f8", ("step",))
v.units = "1"
d.close()

# Two squares and a triangle, numbered from 1, with values on faces, edges
# and nodes.
d = create("faces.nc")
clock(d, 2, "days since 1858-11-17 00:00:00", [52153.0, 52153.5], calendar="standard")
d.createDimension("node", 7)
d.createDimension("edge", 9)
d.createDimension("face", 3)
d.createDimension("corner", 4)
d.createDimension("two", 2)
m = d.createVariable("plan", "i4")
m.cf_role = "mesh_topology"
m.topology_dimension = 2
m.node_coordinates = "plan_x plan_y"
m.face_node_connectivity = "plan_faces"
m.edge_node_connectivity = "plan_edges"
v = d.createVariable("plan_x", "f8", ("node",))
v.standard_name = "projection_x_coordinate"
v[:] = [0, 1, 2, 0, 1, 2, 3]
v = d.createVariable("plan_y", "f8", ("node",))
v.standard_name = "projection_y_coordinate"
v[:] = [0, 0, 0, 1, 1, 1, 0]
v = d.createVariable("plan_faces", "i4", ("face", "corner"), fill_value=np.int32(-999))
v.start_index = 1
v[:] = [[1, 2, 5, 4], [2, 3, 6, 5], [3, 7, 6, -999]]
v = d.createVariable("plan_edges", "i4", ("edge", "two"))
v.start_index = 1
v[:] = [[1, 2], [2, 5], [5, 4], [4, 1], [2, 3], [3, 6], [6, 5], [3, 7], [7, 6]]
for place, count in (("face", 3), ("edge", 9), ("node", 7)):
    v = d.createVariable("on_" + place, "f8", ("time", place))
    v.mesh = "plan"
    v.location = place
    v.units = "W m-2"
    v[:] = [[100 * t + e for e in range(count)] for t in range(2)]
d.close()

# A river of two named reaches; the second bends.
d = create("river.nc")
clock(d, 2, "minutes since 2001-09-01 06:00", [0, 30])
d.createDimension("node", 3)
d.createDimension("edge", 2)
d.createDimension("two", 2)
d.createDimension("vertex", 5)
m = d.createVariable("river", "i4")
m.cf_role = "mesh_topology"
m.topology_dimension = 1
m.node_coordinates = "river_x river_y"
m.edge_node_connectivity = "river_edges"
m.edge_id = "river_names"
m.edge_geometry = "river_course"
for axis, values in (("x", [0, 10, 20]), ("y", [0, 0, 5])):
    v = d.createVariable("river_" + axis, "f8", ("node",))
    v.standard_name = f"projection_{axis}_coordinate"
    v[:] = values
v = d.createVariable("river_edges", "i4", ("edge", "two"))
v[:] = [[0, 1], [1, 2]]
v = d.createVariable("river_names", str, ("edge",))
v[:] = np.array(["L_-24", "L_-23"], object)
g = d.createVariable("river_course", "i4")
g.geometry_type = "line"
g.node_count = "river_course_count"
g.node_coordinates = "river_course_x river_course_y"
v = d.createVariable("river_course_count", "i4", ("edge",))
v[:] = [2, 3]
for axis, values in (("x", [0, 10, 10, 15, 20]), ("y", [0, 0, 0, 7, 5])):
    v = d.createVariable("river_course_" + axis, "f8", ("vertex",))
    v.axis = axis.upper()
    v[:] = values
v = d.createVariable("light", "f8", ("time", "edge"))
v.mesh = "river"
v.location = "edge"
v.units = "W m-2"
v[:] = [[10, 20], [30, 60]]
v = d.createVariable("level", "f8", ("time", "node"))
v.mesh = "river"
v.location = "node"
v.units = "m"
v[:] = [[3, 2, 1], [4, 3, 2]]
d.close()

# Files that must be refused.
d = create("bad_calendar.nc")
clock(d, 2, "days since 2001-01-01", [0, 1], calendar="noleap")
d.createVariable("a", "f8", ("time",))[:] = 1.0
d.close()
d = create("bad_unit.nc")
clock(d, 2, "months since 2001-01-01", [0, 1])
d.createVariable("a", "f8", ("time",))[:] = 1.0
d.close()
d = create("bad_epoch.nc")
clock(d, 2, "days since 1500-01-01", [200000, 200001])
d.createVariable("a", "f8", ("time",))[:] = 1.0
d.close()
d = create("bad_order.nc")
clock(d, 3, "days since 2001-01-01", [0, 2, 1])
d.createVariable("a", "f8", ("time",))[:] = 1.0
d.close()
d = create("bad_mesh.nc")
clock(d, 1, "days since 2001-01-01", [0])
d.createDimension("node", 2)
d.createDimension("edge", 1)
d.createDimension("other", 3)
d.createDimension("two", 2)
m = d.createVariable("line", "i4")
m.cf_role = "mesh_topology"
m.topology_dimension = 1
m.node_coordinates = "line_x line_y"
m.edge_node_connectivity = "line_edges"
for axis in "xy":
    d.createVariable("line_" + axis, "f8", ("node",))[:] = [0, 1]
d.createVariable("line_edges", "i4", ("edge", "two"))[:] = [[0, 1]]
v = d.createVariable("light", "f8", ("time", "other"))
v.mesh = "line"
v.location = "edge"
v[:] = 1.0
d.close()
