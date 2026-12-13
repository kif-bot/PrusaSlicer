| case | result | moved (travel/temperature/custom/other) | added in head | removed | M73/estimates | transitions | order ok | travel height ok | outside blocks ok |
|---|---|---|---|---|---|---|---|---|---|
| seq-xl2t-empty-noramp | identical | 0/0/0/0 | 0 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-empty-ramp | identical | 0/0/0/0 | 0 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-g92-noramp | UNEXPLAINED | 2/0/0/1 | 2 | 1 | 6 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-g92-ramp | UNEXPLAINED | 0/5/0/0 | 10 | 9 | 111 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-park-noramp | UNEXPLAINED | 1/1/0/1 | 4 | 3 | 6 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-park-ramp | UNEXPLAINED | 0/6/0/3 | 8 | 7 | 38 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |

Totals: {'identical': 2, 'UNEXPLAINED': 4}

seq-xl2t-g92-noramp.gcode: moved other 1, added {'M104.1 T1 P72 Q77 S225': 1}, removed ['M104.1 T1 P72 Q76 S225']

seq-xl2t-g92-ramp.gcode: moved other 0, added {'M104.1 T1 P121 Q127 S225': 1, 'M104.1 T1 P48 Q51 S225': 1, 'G1 X92.403 Y102.451 Z22.111 F13757.284': 1, 'G1 X98.043 Y102.887 Z22.382 F15004.646': 1, 'G1 X103.683 Y103.323 Z22.605 F18332.064': 1, 'G1 X109.323 Y103.759 Z22.778 F23562.558': 1, 'G1 X114.963 Y104.196 Z22.901 F24000': 1, 'G1 X126.243 Y105.068 Z23 F24000': 1}, removed ['M104.1 T1 P121 Q126 S225', 'M104.1 T1 P48 Q52 S225', 'G1 Z20 F720', 'G1 X92.403 Y102.451 Z20.611 F13757.284', 'G1 X98.043 Y102.887 Z20.882 F15004.646', 'G1 X103.683 Y103.323 Z21.105 F18332.064', 'G1 X109.323 Y103.759 Z21.278 F23562.558', 'G1 X114.963 Y104.196 Z21.401 F24000', 'G1 X126.243 Y105.068 Z21.5 F24000']

seq-xl2t-park-noramp.gcode: moved other 1, added {'M104.1 T1 P109 Q115 S225': 1, 'M104.1 T1 P48 Q51 S225': 1, 'M104.1 T1 P24 Q25 S225': 1}, removed ['M104.1 T1 P109 Q114 S225', 'M104.1 T1 P48 Q52 S225', 'M104.1 T1 P24 Q26 S225']

seq-xl2t-park-ramp.gcode: moved other 3, added {'G1 X92.403 Y102.451 Z22.111 F13757.284': 1, 'G1 X98.043 Y102.887 Z22.382 F15004.646': 1, 'G1 X103.683 Y103.323 Z22.605 F18332.064': 1, 'G1 X109.323 Y103.759 Z22.778 F23562.558': 1, 'G1 X114.963 Y104.196 Z22.901 F24000': 1, 'G1 X126.243 Y105.068 Z23 F24000': 1}, removed ['G1 Z20 F720', 'G1 X92.403 Y102.451 Z20.611 F13757.284', 'G1 X98.043 Y102.887 Z20.882 F15004.646', 'G1 X103.683 Y103.323 Z21.105 F18332.064', 'G1 X109.323 Y103.759 Z21.278 F23562.558', 'G1 X114.963 Y104.196 Z21.401 F24000', 'G1 X126.243 Y105.068 Z21.5 F24000']
