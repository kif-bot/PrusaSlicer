# Evidence for #467: samples, docs and benchmarks of the G-code post-processors (E06.7)

Base: fork master c951518897 for the "before" checks. Head: the PR branch on master c951518897
(0b5e8c2f58). Release build, Linux.

| File | Content |
|---|---|
| `before-master.txt` | Base: there is no bundle of sample post-processors in `resources/lua`, no section "G-code post-processors" in `doc/Plugin_API.md` and no `post-processor-benchmark` target. |
| `after-ctest.txt` | Head: full ctest, 22/22 suites pass. |
| `after-post-processor-tests.txt` | Head: `slic3r-shared-tests "[samples],[PostProcessor]"` by test case. 100 cases with 3171 assertions, all pass. They include the 11 unit test cases of the bundle and its 10 samples ("Sample: ...", with exact expected outputs) and the 9 cases that run the samples on a sliced plate ("The sample ... a sliced plate"). |
| `after-cli-post-processor-tests.txt` | Head: `slic3r-app-cli-tests "[post_processor]"` by test case. 21 cases with 255 assertions, all pass, including the two new cases with the shipped samples: `plugin post-process` with "pause at height" and the export numbering of "rename with counter". |
| `after-benchmark-smoke.txt` | Head: the `post-processor-benchmark` target on a tiny input only (`POST_PROCESSOR_BENCHMARK_LINES=20000`, `POST_PROCESSOR_BENCHMARK_CUBES=2`). It shows that the target builds and runs and what it reports. These times are not measurements. |
| `repro-852/` | Minimal repro of #852: a bundle whose `float` param has the default 0.02, and the script that runs it with `plugin post-process`. |
| `repro-852-output.txt` | Head: the output of `repro-852/run.sh`. The plugin reads the default as `0.0`. |

Note on the benchmarks: the full measurement (a no-op plugin on a body of 4M lines, and the
sample brick layers end to end on 16 cubes) is not run yet, because performance runs are
postponed for now. The numbers will be added to #467 once they are run.

Note on #852: the sample "arc fitting" works around it with an `int` param in µm (default 20).

Paths are shortened to `<src>`, `<tmp>` and `<deps>`.
