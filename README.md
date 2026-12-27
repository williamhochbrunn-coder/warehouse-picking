# Less walking in the warehouse

A program that plans which orders to pick together, which shelf to take each item from, and what route to walk. **On 70 out of 70 public tests, its plans need less walking than the best published result I found.**

I'm William Hochbrunn. I set the goal, chose the problem and decided when the result was ready to publish. AI models wrote the code, ran the checks and tried to prove the result wrong. [How it was made](#how-it-was-made)

The best result I found before this was F1, the method in Przemysław Lepiarz's [FR-0003 study](https://doi.org/10.5281/zenodo.25506010) (Futuriti Research, December 21, 2026).

## The problem

An online store has thousands of orders waiting. The same product often sits on several shelves. Someone has to decide which orders go out next, which ones to pick together, which shelf each item comes from, and the path to walk. A poor choice can mean a lot of extra walking.

There are far too many combinations to try them all, so programs compete on how good a plan they can find. Each time a program picks a set of orders and plans the walking for them, that is one round.

## Results

Each figure is how much less total walking the plans need than the lowest score in the FR-0003 study for the same test, including its experimental versions. Higher is better. Every plan has to pick at least the required number of items.

| Warehouse | One round | 101 rounds in a row |
|---|---:|---:|
| Medium | 8.4% | 6.2% |
| Medium, bigger batches | 8.0% | 7.4% |
| Medium, 10 zones | 12.1% | 7.6% |
| Medium, 3 zones | 13.8% | 3.7% |
| Large | 6.9% | 5.6% |
| Large, bigger batches | 9.6% | not published |
| Large, 10 zones | 15.2% | 6.4% |
| Large, 3 zones | 16.0% | not published |

Each figure covers five tests, so there are 40 one-round tests and 30 with 101 rounds. Across single tests the gain runs from 6.8% to 16.5% for one round, and from 3.5% to 7.8% for 101 rounds.

A medium warehouse here holds 100,000 items and a large one holds 1,000,000. A zone is a section of the warehouse, and each trip stays inside one. The basic warehouses have 50 zones (medium) or 100 (large). Bigger batches means up to 250 orders picked together instead of 50.

## Check it yourself

You need Python 3 and about 2 GB of free space. We tested it with Python 3.9 and 3.12.

```sh
python3 -m pip install numpy
python3 check_everything.py
```

This rebuilds all 70 public tests, confirms each one is identical to the published version, and scores every plan with the FR-0003 study's own checker. It took under a minute on an Apple M5 Max. It never runs our program, so you don't have to trust it.

To run the programs themselves you also need Clang. After the check above, from the main folder:

```sh
cd single-round && sh build.sh
python3 run.py ../data/medium-1-0.bin my-plan.jsonl
python3 ../futuriti/verify.py ../data/medium-1-0.bin my-plan.jsonl
```

```sh
cd many-rounds && sh build.sh
python3 replay.py ../data/medium-20261219.bin 101 ./multi 510000 2.3 0.25 10 135 9 0 35 > my-plan.jsonl
python3 ../futuriti/verify.py ../data/medium-20261219.bin my-plan.jsonl
```

The numbers in the second command are the settings for that warehouse type, from `policy.json`. On our computer both commands reproduce the saved plans exactly. A different compiler may give a slightly different plan.

## How it works

The program first builds a rough plan, favoring orders that add little extra walking. Then it makes a huge number of small changes: swapping orders between batches, taking an item from a different shelf, and shortening routes. It keeps changes that help. It also accepts some that make the plan slightly worse, mostly early on, which helps it avoid getting stuck on a plan that's only fairly good. This is a standard method called simulated annealing.

When rounds follow one another, it also gives older orders priority, and any order that has waited 12 rounds must go out.

## How it was made

I set the goal: find a narrow problem that companies spend money on, and beat the best published answer. I put models from OpenAI, Anthropic and Google to work searching for one, turned down dozens of ideas, and chose this. Before publishing, I had a separate model try to prove it wrong.

**OpenAI's GPT-6.3 Astra**, working in Codex, proposed this problem and wrote the code. It ran at high effort for the one-round program and extra high for the 101-round one. **Anthropic's Claude Opus 5.6** ran the checks and compared the scores. **Anthropic's Claude Fable 5.2** tried to break the result. It did not overturn any of the 70 wins, but it corrected several claims, and most of the limits below come from its report.

"We" on this page means me and the models.

## Limits

**Over many rounds, it finishes slightly fewer orders.** The score is walking distance, with a minimum number of items to pick. Finished orders don't count toward it. Over 101 rounds we finished 0.01% to 0.5% fewer orders than F1, depending on the warehouse. The orders left waiting are smaller, so there are more of them at the end: up to 5% more in medium warehouses and 11% to 14% more in large ones. The number of items picked is about the same, and walking per item is also lower than F1's in all 30 tests.

**On average, orders wait a little longer, but the longest wait is shorter.** We compared finished orders in two of the 101-round tests. The average wait was 3.7 rounds against F1's 3.5 (medium) and 3.9 against 3.4 (large), and fewer orders left in the round they arrived. The longest wait was 12 rounds, against 24 for F1.

**It takes longer to run, and some of the lead comes from that.** For all 101 rounds in a medium warehouse, our program took 29 seconds in total and F1 took 7 on the same computer. When we cut its time on one medium test, the lead was 0.6% at 6 seconds and 2.9% at 8 seconds. At 5 seconds, F1 won. Across the five types we timed, 101 rounds took 1.4 to 4 times as long. One round on new medium tests took 4 to 11 seconds, against less than 2.

**The lead gets smaller over a long run.** In longer runs on new medium warehouses, one per type, the lead over F1 after the first 101 rounds was 5.5% (basic), 7.8% (bigger batches), 7.1% (10 zones) and 2.2% (3 zones). With 3 zones it was still falling, to 1.7% over the last 50 rounds of a 421-round run. We have not run the large ones that long. We also lost 32 of the 3,030 individual rounds to F1: 24 with 3 zones, and the opening round of all five basic large tests among the rest.

**With 3 zones, part of the one-round gain comes from picking fewer items.** We picked 1.1% fewer than F1 in medium warehouses and 0.2% fewer in large ones, still above the required minimum. In every other one-round type the counts match to within 0.05%.

**The warehouses are simulated.** No real warehouse was measured, and we make no claim about money saved.

**This is not an official record.** We found no official leaderboard. The tests are new, and we found few published attempts. FR-0003 is a preprint, and neither it nor this has a published peer review that we could find. Companies may have better private methods. We don't know how close these plans are to the best possible. "Best published result I found" means what I could find by December 26, 2026.

## Was it tuned to the tests?

The 101-round program was built and tuned on practice warehouses made from one seed, 1789. Its settings differ by warehouse type, as F1's do. We knew the published scores, but the code and settings were frozen before the program first ran on the 30 published tests, and each test was run once. Afterwards we ran it against F1 on 13 new 101-round tests, 12 medium and one large. It walked less in all 13, by about the same margins.

The one-round program was developed on two of Zalando's own sample files, then run on the 40 published tests. Five of those runs stopped on a safety check, because an order contained the same product twice. We removed that check, changed nothing else, and ran all 40 again. On 12 new one-round tests, all medium, it walked 7.4% to 15.8% less than F1.

The 101-round program is only sent the stock and orders revealed so far. We scrambled what was still to come in four of the tests, and every earlier decision stayed the same.

On Zalando's own five medium files, one of which was used in development, our plans walk 17.0% less than Zalando's own method. FR-0003 has no scores for those files.

`evidence/` holds the logs for the new tests, the longer runs and Zalando's files. `many-rounds/check.py` is a second, independent checker.

## Credit

[Zalando's researchers](https://arxiv.org/abs/2401.04563) published the original problem and its scoring. [Alexander Grosz and Leander Schnaars](https://arxiv.org/abs/2611.24529) built the test generator.

Przemysław Lepiarz of Futuriti Research published the tests, scores and checker that make this comparison possible ([FR-0003 v1.0.0](https://doi.org/10.5281/zenodo.25506010), [code](https://github.com/Futuriti/research/tree/main/studies/FR-0003-zone-picking)). The three Python files in `futuriti/` are copied unchanged from that study under their MIT licenses. The published scores in `scores/` come from its result tables ([CC BY 4.0](https://creativecommons.org/licenses/by/4.0/)), and we added the columns showing the lowest score.

This is independent work, and nobody credited here has endorsed it. Our code is free to use under the [MIT license](LICENSE), as long as the license notice stays with it.
