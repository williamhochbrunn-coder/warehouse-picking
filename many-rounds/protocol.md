# How the candidates will be judged

Drafted December 26, 2026. **Rules locked December 27, 2026, with William Hochbrunn's approval**, before any judging seed was drawn and while two entries were still being built. The earlier draft is kept as `protocol-dec26.md`. What changed: bar 3 became a hard rule, the ladder for relaxing bars was removed, the run length became hidden, checks partway through were added, and the time limit became one ceiling for all entries.

**Entries.** Frozen programs, each with one named headline setting per class, a hash list and a freeze time: `round10/v2/fable`, `round10/v4` (Priority), `round10/v5` and `round10/v6`, if finished and frozen. Three references run on the same inputs: F1 (FR-0003 v1.0.0, as published), V1 (as published) and V2 (`round10/v2/astra`, the first candidate). One replay program feeds every program a round at a time: only the stock and orders released so far, never the seed, a file name, the round number or how many rounds will be run. Before judging, the source of each entry is read for any use of the round number or run length. An entry that uses either is out.

**Tests.** The six classes with published 101-round tests (M, M250, M10, M3, L, L10), built by FR-0003's `chain.py`, one seed per test. The judge draws each class's run length for stages A and B, from 101 to 140 rounds, at the same time as the seeds and keeps it hidden until the runs are done. Every test is scored at 40, 70 and 101 rounds and at its end.

| Stage | New seeds per class | Tests | Run by | Use |
|---|---:|---:|---|---|
| A. Choose | 3 | 18 | every entry and the references | picks the winner |
| B. Confirm | 10 | 60 | the winner and the references | the paper's figures |
| C. Published | FR-0003's five | 30 | the winner, once | set beside published scores; decides nothing |

`v2/fable` already ran the 30 published tests once, on December 27, before this lock. The paper says so.

**Why these counts.** From seed to seed, the gap in walking between two programs on one test moves by 0.03 to 0.24 percentage points (`tools/noise.py`). Three seeds a class fix the six-class score to about 0.05 points, enough to rank entries. Stage B is separate because the best of several entries looks a little better on the tests that chose it. It has 60 tests because 59 is the fewest at which a clean sweep supports "at least 95% of such tests pass, with 95% confidence".

**Seeds.** None exists yet and none is named here. The judge draws all 78 from the operating system's random source after the last entry is frozen, redrawing any that appears in this project's files or in FR-0003. The list stays outside every folder a solver job can read. Its salted SHA-256 is recorded at once, and the list is published with the paper. No entry changes between stages.

**Measured on every test**, from the saved plans, after both checkers (FR-0003's `verify.py` and our `check.py`) accept all 101 rounds:
- walking, as FR-0003 scores it and again with its symmetric distance; walking per item picked;
- orders finished; orders left open at the end;
- wait of finished orders in rounds: mean, 95th percentile, longest; age of the oldest open order;
- mean wait by order size; the share of orders that waited longer, and shorter, than under F1;
- mean wait per item, and the total age of the orders left open;
- CPU seconds over all threads, the slowest round by the clock, peak memory.

**Time.** Times are compared only within one session: the programs for a test back to back in rotating order, at most six jobs at once, nothing else heavy running. Ceiling for a headline setting: no more than 10 times V2's CPU seconds in a class, and no round over 20 seconds (medium) or 40 (large). CPU time and slowest round are reported beside every score. The winner also runs stage A with its search cut to 0.9 times F1's CPU time. Reported, not judged.

**The rules.** To win, an entry must meet all of these in every one of the six classes:
1. Less walking than F1 and than V1, over the class's tests together. Walking per item and the number of extra items are reported beside it.
2. On every test, at 101 rounds and at the end, against F1 on the same input: more orders finished, fewer left open and a shorter mean wait.
3. No order, finished or open, waiting more than 12 rounds, at any point.
4. No order size waiting longer on average than under F1, over the class's tests together, at 101 rounds and at the end.
5. No knowledge of when the test ends.

Results at 40 and 70 rounds are reported for every entry and a miss there is named, but does not decide. A crash, a broken time ceiling or a checker failure is a fail. A test is rerun only after a machine fault, and then by every program.

**Score.** Per class, the percentage less walking than F1 over its tests together. Then the plain average of the six classes, so that the large ones do not swamp the rest.

**Winner.** The entry with the highest stage A score among those that meet every rule. No rule is relaxed. If no entry meets them all, there is no winner: the judge reports which rule each entry missed and by how much, and William decides what happens next. The lowest-walking entry is always shown beside the winner, so the cost of the rules is visible.

**Ties.** Scores within 0.10 points tie. The tie goes to the fairest waits: the entry whose worst-off order size compares best with F1. Then less CPU time, then fewer settings.

**Claims.** Only what stages B and C show, counted as they fall ("60 of 60", or "57 of 60"). If the winner fails in stage B the paper says so, and no runner-up is promoted. Every entry's stage A result is published, losers included.
