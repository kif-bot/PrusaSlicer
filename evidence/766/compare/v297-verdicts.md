# V3 corpus: collision verdicts, 2.9.7 (from the #707 r2 re-run) vs 3.0 base and head

| Layout | 2.9.7 | 3.0 base | 3.0 head | collision, 2.9.7 vs head |
|---|---|---|---|---|
| `mk4s-short-far` | none | none | none | = |
| `mk4s-short-close` | A / B | A / B | A / B | = |
| `mk4s-short-medium` | none | none | none | = |
| `mk4s-tall-first` | none | none | none | = |
| `mk4s-short-first` | none | none | none | = |
| `mk4s-two-tall` | none | none | none | = |
| `mk4s-instances-far` | none | none | none | = |
| `mk4s-instances-close` | mk4s-instances-close / mk4s-instances-close | part / part | part / part | = |
| `mk4s-near-bed` | none | none | none | = |
| `mk4s-near-bed-plus` | plate / cube | plate / cube | plate / cube | = |
| `mk4s-rotated` | bar / cube | bar / cube | bar / cube | = |
| `mk4s-mixed8` | m1 / m2 | m1 / m2 | m1 / m2 | = |
| `c1-tall-first` | tower / base | tower / base | tower / base | = |
| `c1-short-first` | none | none | none | = |
| `c1-two-medium` | mid1 / mid2 | mid1 / mid2 | mid1 / mid2 | = |
| `c1-mixed10` | m1 / m2 | m1 / m2 | m1 / m2 | = |
| `c1l-close` | A / B | A / B | A / B | = |
| `c1l-tall-first` | tower / base | tower / base | tower / base | = |
| `xl-close` | A / B | A / B | A / B | = |
| `xl-tall-first` | tower / base | tower / base | tower / base | = |
| `xl-mixed6` | m1 / m2 | m1 / m2 | m1 / m2 | = |
| `mini-tall-first` | tower / base | tower / base | tower / base | = |
| `mini-close` | A / B | A / B | A / B | = |
| `mk39-tall-first` | none | none | none | = |
| `mk39-close` | A / B | A / B | A / B | = |
| `custom-close` | A / B | A / B | A / B | = |
| `custom-far` | none | none | none | = |
| `custom-tall-first` | tall / short | tall / short | tall / short | = |
| `custom-mixed6` | m1 / m2 | m1 / m2 | m1 / m2 | = |
| `issue96-small-tree` | small-tree-1 / small-tree-base | not run | not run | - |

Layouts run: 29; collision verdict different from 2.9.7: 0. Object names differ for `mk4s-instances-close` as in #707 (3.0 names the part). `issue96-small-tree` needs the reporter project, which is not committed; its hulls are nearly round, where the check keeps containing the 2.9.7 polygon.
