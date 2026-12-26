// bounce (Are We Fast Yet): 100 balls with a place and a speed from the pseudo-random generator, moved 50 steps in
// a box, counting how often a ball hits a wall (1331 a run), 20000 runs a round. The result is the count of the
// last run, times the number of runs.
'use strict';
const BALLS = 100;
const STEPS = 50;
const RUNS = 20000;

class Random {
    constructor() {
        this.seed = 74755;
    }

    next() {
        this.seed = ((this.seed * 1309) + 13849) & 65535;
        return this.seed;
    }
}

class Ball {
    constructor(random) {
        this.x = random.next() % 500;
        this.y = random.next() % 500;
        this.xVel = (random.next() % 300) - 150;
        this.yVel = (random.next() % 300) - 150;
    }

    bounce() {
        const xLimit = 500;
        const yLimit = 500;
        let bounced = false;

        this.x += this.xVel;
        this.y += this.yVel;
        if (this.x > xLimit) {
            this.x = xLimit;
            this.xVel = 0 - Math.abs(this.xVel);
            bounced = true;
        }
        if (this.x < 0) {
            this.x = 0;
            this.xVel = Math.abs(this.xVel);
            bounced = true;
        }
        if (this.y > yLimit) {
            this.y = yLimit;
            this.yVel = 0 - Math.abs(this.yVel);
            bounced = true;
        }
        if (this.y < 0) {
            this.y = 0;
            this.yVel = Math.abs(this.yVel);
            bounced = true;
        }
        return bounced;
    }
}

function run() {
    const random = new Random();
    const balls = new Array(BALLS);
    for (let i = 0; i < BALLS; i++) balls[i] = new Ball(random);

    let bounces = 0;
    for (let step = 0; step < STEPS; step++) {
        for (let i = 0; i < BALLS; i++) {
            if (balls[i].bounce()) bounces++;
        }
    }
    return bounces;
}

function oneRound() {
    let bounces = 0;
    for (let n = 0; n < RUNS; n++) bounces = run();
    return bounces * RUNS;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
