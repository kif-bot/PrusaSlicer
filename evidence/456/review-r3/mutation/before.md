### 97aa40191f (before)

| Entry point | Printer | Cases | Reported | Completed | Defects |
|---|---|---|---|---|---|
| 3MF | single tool | 505 | 273 | 216 | 16 |
| --load | single tool | 505 | 272 | 217 | 16 |
| stored printer | single tool | 286 | 4 | 150 | 132 |
| 3MF | MMU3 | 599 | 340 | 243 | 16 |
| --load | MMU3 | 599 | 339 | 244 | 16 |
| stored printer | MMU3 | 330 | 8 | 159 | 163 |
| 3MF | XL multi-tool | 643 | 364 | 263 | 16 |
| --load | XL multi-tool | 643 | 363 | 264 | 16 |
| stored printer | XL multi-tool | 335 | 4 | 164 | 167 |
| 3MF | INDX | 643 | 364 | 267 | 12 |
| --load | INDX | 643 | 363 | 268 | 12 |
| stored printer | INDX | 335 | 4 | 164 | 167 |
| 3MF | SLA | 315 | 212 | 101 | 2 |
| --load | SLA | 315 | 211 | 102 | 2 |
| stored printer | SLA | 156 | 5 | 46 | 105 |
| Connect | single tool | 114 | 4 | 104 | 6 |
| Connect | MMU3 | 177 | 1 | 152 | 24 |
| Connect | XL multi-tool | 176 | 4 | 164 | 8 |
| Connect | INDX | 187 | 4 | 175 | 8 |
| Connect | SLA | 39 | 4 | 33 | 2 |
| **all** | | **7545** | **3143** | **3496** | **906** |

| Entry point | Defect | Cases |
|---|---|---|
| --load | feature of a wrong type throws in a preset condition | 60 |
| --load | exception: index out of range | 2 |
| 3MF | feature of a wrong type throws in a preset condition | 60 |
| 3MF | failed load leaves a project behind | 2 |
| Connect | assertion: printer list left inconsistent by the exception of the previous case | 16 |
| Connect | assertion: material slot count | 16 |
| Connect | assertion: Connect tool count overflow | 7 |
| Connect | exception: vendor or technology lookup | 5 |
| Connect | assertion: evaluator template lookup | 4 |
| stored printer | stored file deleted | 733 |
| stored printer | process aborted (exit 134): what():  Assertion failed at ProjectSettingsInteractor.cpp:81: void Slic3r::Biz::{anonymous}::set_stored_colors(Slic3r::Domain::ConfigContainer&, std::vector<std::string>):     ASSERT(colors.size() == 1); | 1 |
