| case | result | moved (travel/temperature/custom/other) | added in head | removed | M73/estimates | transitions | order ok | travel height ok | outside blocks ok |
|---|---|---|---|---|---|---|---|---|---|
| seq-xl2t-empty-noramp | reordered | 0/2/0/0 | 0 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-empty-ramp | reordered | 0/2/0/0 | 0 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-g92-noramp | reordered | 3/0/0/0 | 0 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-g92-ramp | reordered | 0/2/2/0 | 1 | 0 | 0 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-park-noramp | UNEXPLAINED | 0/7/1/0 | 5 | 5 | 204 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |
| seq-xl2t-park-ramp | reordered | 0/11/1/0 | 1 | 0 | 248 | 1 | 0/1 (master 0/1) | 1/1 | 0/1 |

Totals: {'reordered': 5, 'UNEXPLAINED': 1}

seq-xl2t-park-noramp.gcode: moved other 0, added {'M104.1 T1 P120 Q126 S225': 1, 'M104.1 T1 P109 Q114 S225': 1, 'M104.1 T1 P60 Q65 S225': 1, 'M104.1 T1 P48 Q52 S225': 1, 'M104.1 T1 P24 Q26 S225': 1}, removed ['M104.1 T1 P121 Q126 S225', 'M104.1 T1 P108 Q113 S225', 'M104.1 T1 P60 Q64 S225', 'M104.1 T1 P48 Q51 S225', 'M104.1 T1 P24 Q25 S225']
