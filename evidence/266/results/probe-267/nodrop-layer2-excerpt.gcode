
G1 E-.7 F2700 ; retract
G1 X93.618 Y93.618 Z.4 F21000 ; layer change
G1 X114.812 Y94.008 Z1.511 F13757.273 ; layer change
G1 X117.286 Y94.054 Z1.63 F15004.662 ; layer change
G1 X119.76 Y94.099 Z1.727 F18332.033 ; layer change
G1 X122.235 Y94.145 Z1.803 F21000 ; layer change
G1 X124.709 Y94.19 Z1.857 ; layer change
G1 X129.658 Y94.281 Z1.9 ; layer change
G1 X5 Y5 F6000 ; park

M486 S-1
M486 S1
G1 X134.368 Y94.368 Z1.9 F21000 ; layer change
M73 Q15 S4
G1 Z.6 F720 ; move to first layer point
G1 E.7 F1500 ;  ; unretract
M73 P16 R3
M204 P6000 ; adjust acceleration
;TYPE:Perimeter
;WIDTH:0.449999
G1 F10200
G1 X125.632 Y94.368 E.2957 ; perimeter
G1 X125.632 Y85.632 E.2957 ; perimeter
G1 X134.368 Y85.632 E.2957 ; perimeter
G1 X134.368 Y94.308 E.29367 ; perimeter
