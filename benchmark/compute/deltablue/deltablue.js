// deltablue (Are We Fast Yet): the DeltaBlue incremental one-way constraint solver (Freeman-Benson, Maloney).
// A run is the chain test (a chain of SIZE equal variables, edited at one end) and the projection test
// (SIZE scaled and shifted variables, edited from both sides and through the scale and the offset); RUNS runs a round.
// The result is the sum of the values the last run read back from the variables it checks, times the number of runs.
'use strict';
const SIZE = 100;
const RUNS = 3000;

const NONE = 0;
const FORWARD = 1;
const BACKWARD = 2;

// ------------------------------------------------------------ strengths
class Strength {
    constructor(value) { this.value = value; }

    stronger(other) { return this.value < other.value; }
    weaker(other) { return this.value > other.value; }
    weakest(other) { return other.weaker(this) ? other : this; }

    nextWeaker() {
        if (this.value === 0) return STRONG_PREFERRED;
        if (this.value === 1) return PREFERRED;
        if (this.value === 2) return STRONG_DEFAULT;
        if (this.value === 3) return NORMAL;
        if (this.value === 4) return WEAK_DEFAULT;
        return WEAKEST;
    }
}

const REQUIRED = new Strength(0);
const STRONG_PREFERRED = new Strength(1);
const PREFERRED = new Strength(2);
const STRONG_DEFAULT = new Strength(3);
const NORMAL = new Strength(4);
const WEAK_DEFAULT = new Strength(5);
const WEAKEST = new Strength(6);

// ------------------------------------------------------------ variables
class Variable {
    constructor(value) {
        this.value = value;
        this.constraints = [];
        this.determinedBy = null;
        this.mark = 0;
        this.walkStrength = WEAKEST;
        this.stay = true;
    }

    addConstraint(c) { this.constraints.push(c); }

    removeConstraint(c) {
        const at = this.constraints.indexOf(c);
        if (at >= 0) this.constraints.splice(at, 1);
        if (this.determinedBy === c) this.determinedBy = null;
    }
}

// ------------------------------------------------------------ constraints
// The base class: isInput, isSatisfied, addToGraph, removeFromGraph, chooseMethod, markInputs, inputsKnown,
// output, markUnsatisfied, recalculate and execute are given by the classes below.
class Constraint {
    constructor(strength) { this.strength = strength; }

    addConstraint(planner) {
        this.addToGraph();
        planner.incrementalAdd(this);
    }

    destroyConstraint(planner) {
        if (this.isSatisfied()) planner.incrementalRemove(this);
        else this.removeFromGraph();
    }

    // Tries to satisfy this constraint; gives the constraint it overrode, or null.
    satisfy(mark, planner) {
        this.chooseMethod(mark);
        if (!this.isSatisfied()) {
            if (this.strength === REQUIRED) planner.failures++;
            return null;
        }
        this.markInputs(mark);
        const out = this.output();
        const overridden = out.determinedBy;
        if (overridden !== null) overridden.markUnsatisfied();
        out.determinedBy = this;
        if (!planner.addPropagate(this, mark)) planner.failures++;
        out.mark = mark;
        return overridden;
    }
}

class UnaryConstraint extends Constraint {
    constructor(v, strength) {
        super(strength);
        this.myOutput = v;
        this.satisfied = false;
    }

    isInput() { return false; }
    isSatisfied() { return this.satisfied; }

    addToGraph() {
        this.myOutput.addConstraint(this);
        this.satisfied = false;
    }

    removeFromGraph() {
        this.myOutput.removeConstraint(this);
        this.satisfied = false;
    }

    chooseMethod(mark) {
        this.satisfied = this.myOutput.mark !== mark && this.strength.stronger(this.myOutput.walkStrength);
    }

    markInputs(mark) { }
    inputsKnown(mark) { return true; }
    output() { return this.myOutput; }
    markUnsatisfied() { this.satisfied = false; }

    recalculate() {
        this.myOutput.walkStrength = this.strength;
        this.myOutput.stay = !this.isInput();
        if (this.myOutput.stay) this.execute();
    }
}

class StayConstraint extends UnaryConstraint {
    constructor(v, strength, planner) {
        super(v, strength);
        this.addConstraint(planner);
    }

    execute() { }
}

class EditConstraint extends UnaryConstraint {
    constructor(v, strength, planner) {
        super(v, strength);
        this.addConstraint(planner);
    }

    isInput() { return true; }
    execute() { }
}

class BinaryConstraint extends Constraint {
    constructor(v1, v2, strength) {
        super(strength);
        this.v1 = v1;
        this.v2 = v2;
        this.direction = NONE;
    }

    isInput() { return false; }
    isSatisfied() { return this.direction !== NONE; }

    addToGraph() {
        this.v1.addConstraint(this);
        this.v2.addConstraint(this);
        this.direction = NONE;
    }

    removeFromGraph() {
        this.v1.removeConstraint(this);
        this.v2.removeConstraint(this);
        this.direction = NONE;
    }

    chooseMethod(mark) {
        if (this.v1.mark === mark) {
            this.direction = (this.v2.mark !== mark && this.strength.stronger(this.v2.walkStrength)) ? FORWARD : NONE;
            return;
        }
        if (this.v2.mark === mark) {
            this.direction = (this.v1.mark !== mark && this.strength.stronger(this.v1.walkStrength)) ? BACKWARD : NONE;
            return;
        }
        if (this.v1.walkStrength.weaker(this.v2.walkStrength)) {
            this.direction = this.strength.stronger(this.v1.walkStrength) ? BACKWARD : NONE;
        } else {
            this.direction = this.strength.stronger(this.v2.walkStrength) ? FORWARD : NONE;
        }
    }

    markInputs(mark) { this.input().mark = mark; }

    inputsKnown(mark) {
        const input = this.input();
        return input.mark === mark || input.stay || input.determinedBy === null;
    }

    input() { return this.direction === FORWARD ? this.v1 : this.v2; }
    output() { return this.direction === FORWARD ? this.v2 : this.v1; }
    markUnsatisfied() { this.direction = NONE; }

    recalculate() {
        const input = this.input();
        const out = this.output();
        out.walkStrength = this.strength.weakest(input.walkStrength);
        out.stay = input.stay;
        if (out.stay) this.execute();
    }
}

class EqualityConstraint extends BinaryConstraint {
    constructor(v1, v2, strength, planner) {
        super(v1, v2, strength);
        this.addConstraint(planner);
    }

    execute() { this.output().value = this.input().value; }
}

class ScaleConstraint extends BinaryConstraint {
    constructor(src, scale, offset, dest, strength, planner) {
        super(src, dest, strength);
        this.scale = scale;
        this.offset = offset;
        this.addConstraint(planner);
    }

    addToGraph() {
        super.addToGraph();
        this.scale.addConstraint(this);
        this.offset.addConstraint(this);
    }

    removeFromGraph() {
        super.removeFromGraph();
        this.scale.removeConstraint(this);
        this.offset.removeConstraint(this);
    }

    markInputs(mark) {
        super.markInputs(mark);
        this.scale.mark = mark;
        this.offset.mark = mark;
    }

    execute() {
        if (this.direction === FORWARD) this.v2.value = this.v1.value * this.scale.value + this.offset.value;
        else this.v1.value = Math.trunc((this.v2.value - this.offset.value) / this.scale.value);
    }

    recalculate() {
        const input = this.input();
        const out = this.output();
        out.walkStrength = this.strength.weakest(input.walkStrength);
        out.stay = input.stay && this.scale.stay && this.offset.stay;
        if (out.stay) this.execute();
    }
}

// ------------------------------------------------------------ plans and the planner
class Plan {
    constructor() { this.constraints = []; }

    addConstraint(c) { this.constraints.push(c); }

    execute() {
        for (let i = 0; i < this.constraints.length; i++) this.constraints[i].execute();
    }
}

class Planner {
    constructor() {
        this.currentMark = 0;
        this.failures = 0;
    }

    newMark() {
        this.currentMark++;
        return this.currentMark;
    }

    incrementalAdd(c) {
        const mark = this.newMark();
        let overridden = c.satisfy(mark, this);
        while (overridden !== null) overridden = overridden.satisfy(mark, this);
    }

    incrementalRemove(c) {
        const out = c.output();
        c.markUnsatisfied();
        c.removeFromGraph();
        const unsatisfied = this.removePropagateFrom(out);
        let strength = REQUIRED;
        do {
            for (let i = 0; i < unsatisfied.length; i++) {
                const u = unsatisfied[i];
                if (u.strength === strength) this.incrementalAdd(u);
            }
            strength = strength.nextWeaker();
        } while (strength !== WEAKEST);
    }

    extractPlanFromConstraints(constraints) {
        const sources = [];
        for (let i = 0; i < constraints.length; i++) {
            const c = constraints[i];
            if (c.isInput() && c.isSatisfied()) sources.push(c);
        }
        return this.makePlan(sources);
    }

    makePlan(sources) {
        const mark = this.newMark();
        const plan = new Plan();
        const todo = sources;
        while (todo.length > 0) {
            const c = todo.shift();
            if (c.output().mark !== mark && c.inputsKnown(mark)) {
                plan.addConstraint(c);
                c.output().mark = mark;
                this.addConstraintsConsumingTo(c.output(), todo);
            }
        }
        return plan;
    }

    addPropagate(c, mark) {
        const todo = [];
        todo.push(c);
        while (todo.length > 0) {
            const d = todo.shift();
            if (d.output().mark === mark) {
                this.incrementalRemove(c);
                return false;
            }
            d.recalculate();
            this.addConstraintsConsumingTo(d.output(), todo);
        }
        return true;
    }

    removePropagateFrom(out) {
        out.determinedBy = null;
        out.walkStrength = WEAKEST;
        out.stay = true;
        const unsatisfied = [];
        const todo = [];
        todo.push(out);
        while (todo.length > 0) {
            const v = todo.shift();
            for (let i = 0; i < v.constraints.length; i++) {
                const c = v.constraints[i];
                if (!c.isSatisfied()) unsatisfied.push(c);
            }
            const determining = v.determinedBy;
            for (let i = 0; i < v.constraints.length; i++) {
                const next = v.constraints[i];
                if (next !== determining && next.isSatisfied()) {
                    next.recalculate();
                    todo.push(next.output());
                }
            }
        }
        return unsatisfied;
    }

    addConstraintsConsumingTo(v, coll) {
        const determining = v.determinedBy;
        for (let i = 0; i < v.constraints.length; i++) {
            const c = v.constraints[i];
            if (c !== determining && c.isSatisfied()) coll.push(c);
        }
    }
}

// ------------------------------------------------------------ the two tests
// A chain of n + 1 variables held equal by required constraints, a stay on the last and an edit on the first:
// what is put into the first must arrive in the last.
function chainTest(n) {
    const planner = new Planner();
    let prev = null;
    let first = null;
    let last = null;
    for (let i = 0; i <= n; i++) {
        const v = new Variable(0);
        if (prev !== null) new EqualityConstraint(prev, v, REQUIRED, planner);
        if (i === 0) first = v;
        if (i === n) last = v;
        prev = v;
    }
    new StayConstraint(last, STRONG_DEFAULT, planner);
    const edit = new EditConstraint(first, PREFERRED, planner);
    const edits = [];
    edits.push(edit);
    const plan = planner.extractPlanFromConstraints(edits);
    let sum = 0;
    for (let i = 0; i < 100; i++) {
        first.value = i;
        plan.execute();
        sum += last.value;
    }
    edit.destroyConstraint(planner);
    return sum - planner.failures;
}

function change(v, newValue, planner) {
    const edit = new EditConstraint(v, PREFERRED, planner);
    const edits = [];
    edits.push(edit);
    const plan = planner.extractPlanFromConstraints(edits);
    for (let i = 0; i < 10; i++) {
        v.value = newValue;
        plan.execute();
    }
    edit.destroyConstraint(planner);
}

// n pairs with dst = src * scale + offset: a change of a src moves its dst, a change of a dst moves its src,
// and a change of the scale or of the offset moves every dst.
function projectionTest(n) {
    const planner = new Planner();
    const scale = new Variable(10);
    const offset = new Variable(1000);
    let src = null;
    let dst = null;
    const dests = [];
    for (let i = 0; i < n; i++) {
        src = new Variable(i);
        dst = new Variable(i);
        dests.push(dst);
        new StayConstraint(src, NORMAL, planner);
        new ScaleConstraint(src, scale, offset, dst, REQUIRED, planner);
    }
    let sum = 0;
    change(src, 17, planner);
    sum += dst.value;
    change(dst, 1050, planner);
    sum += src.value;
    change(scale, 5, planner);
    for (let i = 0; i < n - 1; i++) sum += dests[i].value;
    change(offset, 2000, planner);
    for (let i = 0; i < n - 1; i++) sum += dests[i].value;
    return sum - planner.failures;
}

function oneRound() {
    let sum = 0;
    for (let n = 0; n < RUNS; n++) sum = chainTest(SIZE) + projectionTest(SIZE);
    return sum * RUNS;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound();
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
