# #77 - review round 3 of epic #2 (E02): the exact feed rate of the offset compensation

Review round 2 of the epic #2 PR: the test of the wipe tower travel compensating the tool offsets accepted any
explicit feed rate. The production fix (the move carries the travel feed rate) was in round 2.

The checker of round 3 records the effective feed rate of the first XY move after every tool change of a tool
changer, and requires exactly the travel feed rate there. The test "Wipe tower travel compensating different tool
offsets has its own feed rate" asserts it for every tool change, and the checker test "a travel after a tool change at
the feed rate of the tool change G-code" shows that F600 there is reported.

## Environment and result
The transcripts are `../../472/r3/before/tool-change-motion-tests.txt` (0fff59212a) and
`../../472/r3/after/tool-change-motion-tests.txt` (27229c0535 (the PR head after round 3)), see `../../472/r3/README.md`. On both,
the feed rate assertions of the offset compensation test pass, the production fix of round 2 holds, and the matrix
configurations with tool offsets report no feed rate violation. On 0fff59212a the test still fails its final check,
the first XY move after the start G-code at an unknown Z (blocking 1 of the review, `../../472/r3/`). On the new head
it passes.
