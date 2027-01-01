"""Hand out a station's weather every half hour.

    python run.py path/to/libtimeseriesprovider-component.so
"""
import json
import sys
from pathlib import Path

import numpy as np
from hydrocouple.core import ArgumentInputType, ComponentStatus
from hydrocouple.loader import load

SETTINGS = {
    "source": [str(Path(__file__).with_name("station.csv"))],
    # output, name in the file, unit, factor, number to add
    "fields": [["air", "air_temperature", "degC", "", ""],
               ["wind", "wind_kmh", "m/s", "0.27778", ""]],
    "time_step": [1800],
}


def check(component):
    """Stop with the component's own words if something is wrong."""
    if component.status in (ComponentStatus.Invalid, ComponentStatus.Failed):
        sys.exit("\n".join(error.message for error in component.errors()))


def values(output):
    """The newest values of an output."""
    shape = output.shape
    start = [shape[0] - 1] + [0] * (len(shape) - 1)
    count = [1] + list(shape[1:])
    buffer = np.empty(count)
    ok, message = output.get_values_into(buffer, start, count)
    if not ok:
        sys.exit(message)
    return buffer.ravel()


component, info, library = load(sys.argv[1])
arguments = {argument.id: argument for argument in component.arguments}
for name, setting in SETTINGS.items():
    ok, message = arguments[name].initialize(json.dumps({"values": setting}), ArgumentInputType.JSON)
    if not ok:
        sys.exit(f"{name}: {message}")

component.initialize()
check(component)
component.validate()
check(component)
component.prepare()
check(component)

outputs = {output.id: output for output in component.outputs}


def show():
    print("  ".join(f"{name} {values(output)[0]:6.2f}" for name, output in outputs.items()))


show()
while component.status != ComponentStatus.Done:
    component.update()
    check(component)
    show()
component.finish()
