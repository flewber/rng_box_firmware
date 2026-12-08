# Life reveal exploration (host tools, not firmware)

Exploration for a Game of Life name reveal and startup animation (planning repo T025).
Nothing here runs on the box. `export_demos.py` turns the results into `rng_box/demo_data.h`,
which the box plays under Settings > Life demos.

- `rev.py`: SAT search backwards from text. Each generation is a grid of variables, the
  Life rule between generations is CNF (a capped totalizer counts each cell's neighbours).
  The last generation is pinned to the word on an empty torus; a random share of
  generation-0 cells is pinned to random values so the start looks like noise.
  Example: `python rev.py --N 3 --fix 0.3 --seed 1 --out k.json` (50 x 37, 8 px cells).
- `stilltext.py`: MaxSAT search for the still life closest to a text bitmap
  (`--lines "Random|Number|Generator|Box"`, `--scale 2` for thick strokes).
- `rev2.py`: backwards search to any target pattern (for example a still-life word) on the
  100 x 75 board.
- `gliders.py`: forward search, four gliders from the corners into still-life text, random
  placements, records when the board settles and what is left.
- `build_page.py` + `page.tpl.html`: collects the results into one HTML player page.
- `export_demos.py`: writes `rng_box/demo_data.h` (generation 0 of each demo plus the
  expected reveal and settle numbers, which the box checks over serial).

Setup: `uv venv .venv && uv pip install --python .venv/bin/python python-sat numpy`.
The random pinning uses Python's `random` on the host. The box itself has no PRNG
(D019); a precomputed reveal board only looks random and must be labelled as such next
to its data in the firmware.
