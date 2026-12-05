
# Sharp's speed, version by version

Made by `benchmark/track.sh` (it says how to add a version); do not edit by hand.
Each version has a page of its own (`<version>.md`), and its numbers in `data/`.
Numbers are only compared on one machine.

## AMD Ryzen 7 9700X 8-Core Processor, 16 threads, 15 GB

### The Benchmarks Game (track sizes, seconds from start to exit), built with `-O`

| test | 0.2.9 | 0.5.13 | 0.5.14 | 0.6.0 |
|---|---|---|---|---|
| binarytrees | 57.59 s | 2.58 s | 2.52 s | 2.63 s |
| fannkuchredux | 51.54 s | 2.48 s | 2.50 s | 2.53 s |
| fasta | 25.95 s | 1.99 s | 1.99 s | 2.03 s |
| mandelbrot | 47.75 s | 2.01 s | 2.01 s | 2.03 s |
| nbody | 70.62 s | 2.00 s | 2.01 s | 2.05 s |
| spectralnorm | 72.79 s | 2.03 s | 2.03 s | 2.02 s |

### kostya (seconds the program measures around its work), built with `-O`

| test | 0.2.9 | 0.5.13 | 0.5.14 | 0.6.0 |
|---|---|---|---|---|
| base64 | 162.05 s | 4.46 s | 4.40 s | 4.34 s |
| bench.b | 67.47 s | 3.67 s | 3.54 s | 3.77 s |
| json | did not finish in 20 minutes (short of memory at this size) | 2.28 s | 2.29 s | 2.46 s |
| mandel.b | 725.76 s | 71.41 s | 70.37 s | 70.36 s |
| matmul | 96.37 s | 4.45 s | 4.50 s | 4.42 s |
| primes | 495.93 s | 2.04 s | 1.96 s | 2.25 s |

### File I/O (seconds the program measures around its work), built with `-O`

| test | 0.2.9 | 0.5.13 | 0.5.14 | 0.6.0 |
|---|---|---|---|---|
| fileio | 91.86 s | 53.72 s | 53.60 s | 1.79 s |

### sweep (milliseconds of one round), built with `-O`

| test | 0.2.9 | 0.5.13 | 0.5.14 | 0.6.0 |
|---|---|---|---|---|
| calls |   |   |   | 21.4 ms |
| chain |   |   |   | 28.9 ms |
| characters |   |   |   | 6.4 ms |
| closure |   |   |   | 10.2 ms |
| csv |   |   |   | 28.6 ms |
| dispatch |   |   |   | 128.8 ms |
| exceptions |   |   |   | 27.5 ms |
| file |   |   |   | 19.8 ms |
| int_mix |   |   |   | 68.4 ms |
| json |   |   |   | 185.3 ms |
| map |   |   |   | 152.9 ms |
| math_abs |   |   |   | 1.9 ms |
| math_atan2 |   |   |   | 28.7 ms |
| math_cos |   |   |   | 23.7 ms |
| math_exp |   |   |   | 11.3 ms |
| math_floor |   |   |   | 1.9 ms |
| math_log |   |   |   | 10.9 ms |
| math_min |   |   |   | 2.7 ms |
| math_pow |   |   |   | 27.4 ms |
| math_sin |   |   |   | 23.3 ms |
| math_sqrt |   |   |   | 4.7 ms |
| math_tan |   |   |   | 22.7 ms |
| matrix |   |   |   | 1.7 ms |
| objects |   |   |   | 5.0 ms |
| pipeline |   |   |   | 18.2 ms |
| sieve |   |   |   | 7.3 ms |
| sort |   |   |   | 67.7 ms |
| stream |   |   |   | 28.4 ms |
| tasks |   |   |   | 53.4 ms |
| threads |   |   |   | 8.0 ms |
| trig |   |   |   | 77.6 ms |
