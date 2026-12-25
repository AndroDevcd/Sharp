# The compute suite: results

2026-12-24, 3 runs of each program in each language (the middle value).

- C (gcc -O2): gcc (Ubuntu 13.3.0-6ubuntu2~24.04.2) 13.3.0
- Java: openjdk version "21.0.13.1" 2026-11-17
- Node: node v18.19.1
- Sharp -O: the working tree, sharp 4.1.15r21 build-3

## ONE ROUND ONCE THE PROGRAM IS WARM (milliseconds; in brackets: times C)

| program | C (gcc -O2) | Java | Node | Sharp -O |
|---|---:|---:|---:|---:|
| sieve | 15.9 | 12.3 (0.77x) | 25.6 (1.61x) | 21.1 (1.33x) |
| levenshtein | 58.8 | 130.5 (2.22x) | 220.2 (3.75x) | 203.8 (3.47x) |
| sort | 59.4 | 57.2 (0.96x) | 100.3 (1.69x) | 69.7 (1.17x) |
| dijkstra | 87.3 | 87.3 (1.00x) | 177.6 (2.03x) | 121.0 (1.39x) |
| wordfreq | 82.3 | 192.5 (2.34x) | 324.1 (3.94x) | 551.3 (6.70x) |
| lzw | 108.3 | 117.8 (1.09x) | 213.0 (1.97x) | 136.8 (1.26x) |
| richards | 64.6 | 75.3 (1.16x) | 92.4 (1.43x) | 210.7 (3.26x) |
| queens | 87.8 | 163.7 (1.86x) | 321.8 (3.66x) | 250.6 (2.85x) |
| towers | 99.9 | 149.0 (1.49x) | 280.8 (2.81x) | 775.8 (7.77x) |
| havlak | 139.5 | 102.7 (0.74x) | 163.0 (1.17x) | 444.4 (3.19x) |
| list | 124.9 | 158.3 (1.27x) | 305.6 (2.45x) | 499.4 (4.00x) |
| storage | 132.0 | 19.5 (0.15x) | 47.4 (0.36x) | 93.5 (0.71x) |
| brainfuck | 104.1 | 70.7 (0.68x) | 141.0 (1.35x) | 136.9 (1.32x) |
| matmul | 80.3 | 77.5 (0.97x) | 91.9 (1.14x) | 89.0 (1.11x) |
| sha256 | 82.5 | 88.2 (1.07x) | 110.3 (1.34x) | 218.4 (2.65x) |
| deltablue | 189.5 | 172.2 (0.91x) | 153.7 (0.81x) | 479.4 (2.53x) |
| permute | 93.7 | 112.2 (1.20x) | 255.2 (2.72x) | 165.8 (1.77x) |
| bounce | 78.1 | 112.4 (1.44x) | 186.4 (2.39x) | 400.3 (5.13x) |
| cd | 115.8 | 73.8 (0.64x) | 149.0 (1.29x) | 207.3 (1.79x) |
| json | 108.5 | 74.0 (0.68x) | 127.8 (1.18x) | 295.7 (2.72x) |

## THE WHOLE RUN, START TO EXIT (milliseconds; in brackets: times C)

| program | C (gcc -O2) | Java | Node | Sharp -O |
|---|---:|---:|---:|---:|
| sieve | 640.1 | 616.6 (0.96x) | 1148.9 (1.79x) | 865.4 (1.35x) |
| levenshtein | 1185.8 | 2688.3 (2.27x) | 4424.0 (3.73x) | 4105.2 (3.46x) |
| sort | 3586.2 | 3544.8 (0.99x) | 6210.2 (1.73x) | 4248.0 (1.18x) |
| dijkstra | 2625.4 | 2792.0 (1.06x) | 5431.8 (2.07x) | 3794.0 (1.45x) |
| wordfreq | 668.5 | 1769.2 (2.65x) | 2738.8 (4.10x) | 4456.5 (6.67x) |
| lzw | 3269.0 | 3705.8 (1.13x) | 6513.1 (1.99x) | 4136.7 (1.27x) |
| richards | 1299.9 | 1562.3 (1.20x) | 1954.7 (1.50x) | 4235.5 (3.26x) |
| queens | 1407.0 | 2747.3 (1.95x) | 5244.5 (3.73x) | 4022.7 (2.86x) |
| towers | 602.2 | 954.9 (1.59x) | 1783.4 (2.96x) | 4679.1 (7.77x) |
| havlak | 1411.5 | 1494.0 (1.06x) | 1786.7 (1.27x) | 4541.6 (3.22x) |
| list | 1007.1 | 1347.8 (1.34x) | 2535.8 (2.52x) | 4024.5 (4.00x) |
| storage | 5269.7 | 1429.8 (0.27x) | 2010.5 (0.38x) | 3760.2 (0.71x) |
| brainfuck | 3130.0 | 2210.5 (0.71x) | 4421.2 (1.41x) | 4122.7 (1.32x) |
| matmul | 3643.5 | 3679.3 (1.01x) | 4321.2 (1.19x) | 4005.0 (1.10x) |
| sha256 | 1661.5 | 1829.9 (1.10x) | 2297.3 (1.38x) | 4396.7 (2.65x) |
| deltablue | 1881.8 | 1988.6 (1.06x) | 1643.4 (0.87x) | 4796.4 (2.55x) |
| permute | 2350.1 | 2861.1 (1.22x) | 6512.2 (2.77x) | 4170.4 (1.77x) |
| bounce | 943.1 | 1468.3 (1.56x) | 2334.2 (2.48x) | 4826.1 (5.12x) |
| cd | 2365.6 | 1930.4 (0.82x) | 3141.2 (1.33x) | 4182.5 (1.77x) |
| json | 1645.4 | 1550.5 (0.94x) | 2032.2 (1.24x) | 4465.3 (2.71x) |

## SHARP AGAINST EACH OF THE OTHERS

`their time / Sharp's time` for every program both ran well: above 1, Sharp is the faster one.

| against | time | Sharp faster on | middle | all together (geometric mean) | from | to |
|---|---|---:|---:|---:|---:|---:|
| C (gcc -O2) | steady | 1 of 20 | 0.39x | 0.43x | 0.13x (towers) | 1.41x (storage) |
| C (gcc -O2) | whole | 1 of 20 | 0.39x | 0.43x | 0.13x (towers) | 1.40x (storage) |
| Java | steady | 0 of 20 | 0.38x | 0.43x | 0.19x (towers) | 0.87x (matmul) |
| Java | whole | 0 of 20 | 0.44x | 0.49x | 0.20x (towers) | 0.92x (matmul) |
| Node | steady | 9 of 20 | 0.67x | 0.74x | 0.32x (deltablue) | 1.56x (lzw) |
| Node | whole | 9 of 20 | 0.69x | 0.76x | 0.34x (deltablue) | 1.57x (lzw) |

## EVERY PROGRAM, SHARP AGAINST THE OTHERS (steady; above 1: Sharp is faster)

| program | against C (gcc -O2) | against Java | against Node |
|---|---:|---:|---:|
| sieve | 0.75x | 0.58x | 1.21x |
| levenshtein | 0.29x | 0.64x | 1.08x |
| sort | 0.85x | 0.82x | 1.44x |
| dijkstra | 0.72x | 0.72x | 1.47x |
| wordfreq | 0.15x | 0.35x | 0.59x |
| lzw | 0.79x | 0.86x | 1.56x |
| richards | 0.31x | 0.36x | 0.44x |
| queens | 0.35x | 0.65x | 1.28x |
| towers | 0.13x | 0.19x | 0.36x |
| havlak | 0.31x | 0.23x | 0.37x |
| list | 0.25x | 0.32x | 0.61x |
| storage | 1.41x | 0.21x | 0.51x |
| brainfuck | 0.76x | 0.52x | 1.03x |
| matmul | 0.90x | 0.87x | 1.03x |
| sha256 | 0.38x | 0.40x | 0.51x |
| deltablue | 0.40x | 0.36x | 0.32x |
| permute | 0.56x | 0.68x | 1.54x |
| bounce | 0.19x | 0.28x | 0.47x |
| cd | 0.56x | 0.36x | 0.72x |
| json | 0.37x | 0.25x | 0.43x |

How far the runs of one program in one language were apart (largest minus smallest whole run, of the middle one): 1 % in the middle, 11 % at most.
