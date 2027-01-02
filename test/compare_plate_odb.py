"""Run with Abaqus 2024 Python in a directory containing blockA1..2.odb or plateB1..3.odb."""
import csv
import math
import os
import sys

from abaqusConstants import INTEGRATION_POINT, NODAL
from odbAccess import openOdb


def compare(name, native_root):
    with open(os.path.join(native_root, name, 'native.csv')) as source:
        native = {(kind, int(label), int(ip)): tuple(map(float, data))
                  for kind, label, ip, *data in csv.reader(source)}
    odb = openOdb(name + '.odb', readOnly=True)
    try:
        if len(odb.rootAssembly.instances) != 1:
            raise ValueError('Expected a single plate')
        frame = odb.steps['Static-1'].frames[-1]
        if abs(frame.frameValue - 1.) > 1.e-8:
            raise ValueError('Incomplete static step')
        # Single-precision ODB output. A has much larger displacements and reactions.
        limits = (1.e-8, 5.e-3, 5.e-5) if name.startswith('blockA') else (1.e-9, 1.e-4, 1.e-5)
        for key, location, tolerance in zip(('U', 'RF', 'S'), (NODAL, NODAL, INTEGRATION_POINT), limits):
            field = frame.fieldOutputs[key]
            components = ('11', '22', '33', '12', '13', '23') if key == 'S' else ('1', '2', '3')
            order = [field.componentLabels.index(key + c) for c in components]
            maximum = 0.
            count = 0
            for value in field.values:
                if value.position != location:
                    raise ValueError('Unexpected field position')
                label, ip = (value.elementLabel, value.integrationPoint) if key == 'S' else (value.nodeLabel, 0)
                target = native.pop((key, label, ip))
                for index, column in enumerate(order):
                    difference = abs(target[index] - value.data[column])
                    if not math.isfinite(difference):
                        raise ValueError('Nonfinite comparison')
                    maximum = max(maximum, difference)
                count += 1
            print(name, key, location, count, 'maxAbs', maximum, 'limit', tolerance)
            if not count or maximum > tolerance:
                raise ValueError('Out of tolerance')
        if native:
            raise ValueError('Missing ODB output')
    finally:
        odb.close()


for case in sys.argv[2:]:
    compare(case, sys.argv[1])
