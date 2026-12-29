# Less walking in the warehouse

Two programs that plan which orders to pick together, which shelf to take each item from, and what route to walk. **On 70 out of 70 public tests, their plans need less walking than the best published result I found, by 21.9% on average.**

This is version 2. Version 1, of December 26, 2026, averaged about 9.1% on the same tests, and version 2 walks less than it on all 70. [What version 1 was](#what-version-1-was)

I'm William Hochbrunn. I directed this work, and I work with frontier AI models from OpenAI, Anthropic and Google. I set the goal and chose the problem. The models wrote the code, ran the tests and tried to prove the result wrong. [How it was made](#how-it-was-made)

The published result to beat is F1, the method in Przemysław Lepiarz's [FR-0003 study](https://doi.org/10.5281/zenodo.25506010) (Futuriti Research, December 21, 2026).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="paper/chart-dark.svg">
  <img src="paper/chart.svg" width="800" alt="Bar chart of how much less walking the plans need than the best published result, by kind of warehouse: 17.2% to 29.5% for one round and 17.6% to 24.0% for 101 rounds. The table under Results has every figure.">
</picture>

**The paper:** [six pages](paper/paper.pdf), with a [supplement](paper/supplement.pdf) that has the full method, tables and proof.

## The problem

An online store has thousands of orders waiting, and the same product often sits on several shelves. Someone has to decide which orders go out next, which ones to pick together, which shelf each item comes from, and the path to walk.

There are far too many combinations to try them all, so programs compete on how good a plan they can find. Each time a program picks a set of orders and plans the walking for them, that is one round.

## Results

Each figure is how much less total walking the plans need than the lowest score in the FR-0003 study for the same test, under the benchmark's own arrival rule and counting the study's experimental versions. Every plan has to pick at least the required number of items.

| Warehouse | One round | 101 rounds in a row |
|---|---:|---:|
| Medium | 17.2% | 17.6% |
| Medium, bigger batches | 17.6% | 20.6% |
| Medium, 10 zones | 21.8% | 22.1% |
| Medium, 3 zones | 22.7% | 24.0% |
| Large | 20.5% | 18.3% |
| Large, bigger batches | 23.6% | not published |
| Large, 10 zones | 29.3% | 21.9% |
| Large, 3 zones | 29.5% | not published |

Each figure covers five tests: 40 one-round tests and 30 with 101 rounds, each run once. Across single tests the gain runs from 15.6% to 29.8% for one round, and from 17.5% to 24.1% for 101 rounds.

The one-round figures use the setting `quick`, which stays inside the study's own time allowance on our Mac. With more computing time (the setting `deep`, over that allowance on 6 of 8 types) the one-round average rises from 22.8% to 24.7%.

A medium warehouse here holds 100,000 items and a large one 1,000,000. A zone is a section of the warehouse, and each trip stays inside one. The basic warehouses have 50 zones (medium) or 100 (large). Bigger batches means up to 250 orders picked together instead of 50.

### 60 new tests

Earlier builds of ours had run on the 30 public tests of 101 rounds. So the finished program was also run on 60 new tests, ten per warehouse type, from seeds drawn after it was frozen. Each ran for 105 to 134 rounds, and the program was not told how many.

After 101 rounds it had walked 20.9% less than F1 on average, and less than F1 and version 1 on all 60. On all 60 it had also finished more orders than F1, left fewer open and kept the average wait shorter, after 101 rounds and at the end. No order waited more than 12 rounds; under F1 the longest wait was 27.

## Check it yourself

You need Python 3 and about 2 GB of free space.

```sh
python3 -m pip install numpy
python3 check_everything.py
```

This rebuilds all 70 public tests, confirms each one is identical to the published version, and scores every plan with the FR-0003 study's own checker. It never runs our programs, so you don't have to trust them. With `--all` it also scores the 40 plans made with more computing time. That took 32 seconds on an Apple M5 Max.

To run the programs themselves you also need Clang. After the check above, from the main folder:

```sh
cd single-round && sh build.sh
./pick ../data/medium-1-0.bin my-plan.jsonl quick
python3 ../futuriti/verify.py ../data/medium-1-0.bin my-plan.jsonl
```

```sh
cd many-rounds && sh build.sh
python3 replay.py ../data/medium-20261219.bin 101 ./pick deep > my-plan.jsonl
python3 ../futuriti/verify.py ../data/medium-20261219.bin my-plan.jsonl
```

The second program builds only on a Mac with an Apple chip, and its run takes about 5 minutes. On our computer both commands reproduce the saved plans byte for byte. Add `verbose=0` to the first to silence its progress lines.

`new-tests/` holds the seeds and scores of the 60 new tests. Run there, `python3 make_test.py medium SEED` rebuilds one and compares it with the test we used. Each is Futuriti's generator output with orders appended so that 140 rounds fit.

## How it works

Both programs use simulated annealing, a standard method. They start from a rough plan and make millions of small changes. They keep changes that help. Early on they also accept some that make the plan slightly worse, so they don't get stuck on a plan that's only fairly good.

Over 101 rounds the program also looks ahead: an order whose items will be hard to reach later earns more for being picked now, and any order that has waited 12 rounds must go out. It runs its own copy of F1 on what it has seen so far. It uses that copy's counts, never its plans, to leave fewer orders open than F1 would.

## What version 1 was

Version 1 ([archived copy](https://doi.org/10.5281/zenodo.25672298), tag `v1.0.0` in this repository) was published on December 26, 2026, with code by OpenAI's GPT-6.3 Astra. Its plans needed 6.8% to 16.5% less walking than the best published result for one round, and 3.5% to 7.8% less for 101 rounds. But over 101 rounds it finished slightly fewer orders than F1, and with 3 zones part of its one-round gain came from picking fewer items.

Version 2 is two new programs. Over 101 rounds it finishes more orders than F1, and with 3 zones its one-round plans hold more items than version 1's.

## How it was made

**Anthropic's Claude Opus 5.6** wrote both programs. The search in the 101-round program grew out of an earlier one by **Anthropic's Claude Fable 5.2**. A separate Claude Opus 5.6 session was the judge: it drew the seeds, ran every test and made the last two changes to the 101-round program (see Limits).

Then a separate Claude Fable 5.2 session, which had built neither program, tried to break the result. Its own checker accepted all 480 plans it rescored, its own build of F1 reproduced all 70 of the study's F1 results, and both programs rebuilt to the same bytes. It replaced everything not yet released in three tests, and no earlier decision changed. No walking figure broke. It did correct one sentence of ours, a count of orders, and it narrowed what we can say about service. Most of the limits below come from its report.

"We" on this page means me and the models.

## Limits

**More computing.** The 101-round program took 8 to 46 times F1's computing time, and most of its lead comes from that: a lighter setting at about F1's time walked 8.5% less than F1 on the 60 new tests, against 20.9%. One round takes 4 to 16 times F1's time, and we have no one-round result at F1's time. In later tests, version 1 was given about as much computing time as version 2. Version 2 still walked less on all 14 tests, by 6.3% on average, not 15.5%.

**The time allowance.** On our Mac the 101-round program also stays inside the study's allowance. The study's laptop is slower, and we have not tested there.

**More items.** Over 101 rounds the program picked 1.47% more items than F1. That walking is counted, and per item it walked 22.0% less. But each item picked releases the next, so picking more also brings in more orders.

**Service.** It beat F1 on the three measures the rules named, not on every measure. About 42% of orders waited longer than under F1 and 40% shorter. The average is shorter because F1's very long waits are gone. The orders still open after 101 rounds were older than F1's in large warehouses with 10 zones (all ten tests) and in medium ones with 3 zones (7 of 10). Against the study's slower control method it finished fewer orders on 20 of the 30 public tests.

**Stray one-item orders.** The generator leaves at most one in a test, and the 60 tests held 21. Seven waited longer than under F1, seven shorter and seven the same, and in three medium types their average was longer. Read strictly, they miss the judging rule that no order size may wait longer on average than under F1. I accepted the program knowing that. Orders of 2 to 6 items waited less on average in every type.

**The judge changed the program.** The rules (`many-rounds/protocol.md`) were fixed before any judging seed was drawn, but entries were judged one after another, not together as planned. An earlier build passed on walking and service, but it was just over the limit on computing time and capped orders differently in the first round. The judge cut its search by 10%, removed that cap, froze the program and drew new seeds, knowing the earlier build's results. The results of the two entries judged before it (v5 and v6), and the seeds they ran on, are in `new-tests/earlier-results.csv` and `earlier-seeds.json`. The one-round program was not judged on new tests.

**It counts its own rounds.** The judging rules bar a program from using the round number. The 101-round program is never sent it, but it keeps its own count, to know how long each order has waited and to set up its copies of F1 at the start. Read strictly, that breaks the rule. The count doesn't tell the program when a run will end.

**Six warehouse types, one computer.** The 101-round program has settings only for the benchmark's six types, tuned on warehouses from the same generator, and stops with an error on any other. It builds only on an Arm computer, and everything was tested on one Apple M5 Max. The saved plans can be checked on any computer.

**Simulated, and not an official record.** No real warehouse was measured, and we make no claim about money saved. We found no official leaderboard and few published attempts. FR-0003 is a preprint, and neither it nor this has a published peer review that we could find. Companies may have better private methods. "Best published result I found" means what I could find by December 28, 2026.

## Credit

[Zalando's researchers](https://arxiv.org/abs/2401.04563) published the original problem and its scoring. [Alexander Grosz and Leander Schnaars](https://arxiv.org/abs/2611.24529) built the test generator.

Przemysław Lepiarz of Futuriti Research published the tests, scores and checker that make this comparison possible ([FR-0003 v1.0.0](https://doi.org/10.5281/zenodo.25506010), [code](https://github.com/Futuriti/research/tree/main/studies/FR-0003-zone-picking)). The three Python files in `futuriti/` are copied unchanged from that study under their MIT licenses. `many-rounds/src/f1.hpp` is our C++ port of the study's F1, under the same notice (`futuriti/LICENSE-FUTURITI`). The published scores in `scores/` come from the study's result tables ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), and we added the columns showing the lowest score.

This is independent work, and nobody credited here has endorsed it. Our code is free to use under the [MIT license](LICENSE), as long as the license notice stays with it.
