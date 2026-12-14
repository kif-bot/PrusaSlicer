# Base variant of tests/fff_print/test_sequential_clearance.cpp: the new tests with the plater
# outline of the base (the hull at the nozzle level) and without the new shape fields.
import subprocess
head = open('tests/fff_print/test_sequential_clearance.cpp').read()
master = subprocess.run(['git', 'show', 'origin/master:tests/fff_print/test_sequential_clearance.cpp'], capture_output=True, text=True).stdout
s = head
a = s.index('namespace {\n\n// The square of half the size'); b = s.index('TEST_CASE(\n    "Sequential clearance hull is in bed orientation')
ma = master.index('TEST_CASE_METHOD(\n    ResourcesFixture,\n    "Sequential clearance shape: gantry model or clearance radius"'); mb = master.index('TEST_CASE(\n    "Sequential clearance hull is in bed orientation')
s = s[:a] + master[ma:mb] + s[b:]
old = '    return sequential_clearance_outline(instance, shape);'
assert old in s
s = s.replace(old, '    // Base: the plater drew the outline of the hull at the nozzle level.\n    return sequential_clearance_outline(sequential_clearance_hull(instance), shape);')
old = '        REQUIRE(sequential_clearance_shape(config).nozzle_boxes.size() == 1);\n'
assert old in s; s = s.replace(old, '')
a = s.index('    SECTION("On a printer without a gantry model the plater draws the zone of the check")')
b = s.index('\n    }\n', s.index('far_box.max.y()', a)) + len('\n    }\n')
s = s[:a].rstrip(' ').rstrip('\n') + '\n' + s[b:]
assert 'nozzle_boxes' not in s
open('evidence-906/basesrc/tests/fff_print/test_sequential_clearance.cpp', 'w').write(s)
