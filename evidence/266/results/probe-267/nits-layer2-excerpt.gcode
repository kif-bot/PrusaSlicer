
G1 E-.7 F2700 ; retract
G1 X93.618 Y93.618 Z.4 F21000 ; layer change
G1 X114.812 Y94.008 Z1.511 F13757.273 ; layer change
G1 X117.286 Y94.054 Z1.63 F15004.662 ; layer change
G1 X119.76 Y94.099 Z1.727 F18332.033 ; layer change
G1 X122.235 Y94.145 Z1.803 F21000 ; layer change
G1 X124.709 Y94.19 Z1.857 ; layer change
G1 X129.658 Y94.281 Z1.9 ; layer change
G1 X5 Y5 F6000 ; park

G1 Z.6 F720 ; travel to first layer point
M73 Q15 S4
G1 X22.44 Y17.048 Z1.711 F13757.274 ; travel to first layer point
G1 X24.477 Y18.455 Z1.83 F15004.659 ; travel to first layer point
G1 X26.513 Y19.861 Z1.927 F18332.032 ; travel to first layer point
G1 X28.549 Y21.268 Z2.003 F21000 ; travel to first layer point
G1 X30.585 Y22.674 Z2.057 ; travel to first layer point
G1 X34.658 Y25.488 Z2.1 ; travel to first layer point
M486 S-1
M486 S1
G1 X134.368 Y94.368 ; travel to first layer point
G1 Z.6 F720 ; travel to first layer point
G1 E.7 F1500 ;  ; unretract
M73 P16 R3
M204 P6000 ; adjust acceleration
