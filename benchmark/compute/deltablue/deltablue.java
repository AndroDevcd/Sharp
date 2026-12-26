// deltablue (Are We Fast Yet): the DeltaBlue incremental one-way constraint solver (Freeman-Benson, Maloney).
// A run is the chain test (a chain of SIZE equal variables, edited at one end) and the projection test
// (SIZE scaled and shifted variables, edited from both sides and through the scale and the offset); RUNS runs a round.
// The result is the sum of the values the last run read back from the variables it checks, times the number of runs.
import java.util.ArrayList;

public class deltablue {
    static final int SIZE = 100;
    static final int RUNS = 3000;

    static final int NONE = 0;
    static final int FORWARD = 1;
    static final int BACKWARD = 2;

    // ------------------------------------------------------------ strengths
    static final class Strength {
        static final Strength REQUIRED = new Strength(0);
        static final Strength STRONG_PREFERRED = new Strength(1);
        static final Strength PREFERRED = new Strength(2);
        static final Strength STRONG_DEFAULT = new Strength(3);
        static final Strength NORMAL = new Strength(4);
        static final Strength WEAK_DEFAULT = new Strength(5);
        static final Strength WEAKEST = new Strength(6);

        final long value;

        Strength(long value) { this.value = value; }

        boolean stronger(Strength other) { return value < other.value; }
        boolean weaker(Strength other) { return value > other.value; }
        Strength weakest(Strength other) { return other.weaker(this) ? other : this; }

        Strength nextWeaker() {
            if (value == 0) return STRONG_PREFERRED;
            if (value == 1) return PREFERRED;
            if (value == 2) return STRONG_DEFAULT;
            if (value == 3) return NORMAL;
            if (value == 4) return WEAK_DEFAULT;
            return WEAKEST;
        }
    }

    // ------------------------------------------------------------ variables
    static final class Variable {
        long value;
        ArrayList<Constraint> constraints = new ArrayList<>();
        Constraint determinedBy = null;
        long mark = 0;
        Strength walkStrength = Strength.WEAKEST;
        boolean stay = true;

        Variable(long value) { this.value = value; }

        void addConstraint(Constraint c) { constraints.add(c); }

        void removeConstraint(Constraint c) {
            constraints.remove(c);
            if (determinedBy == c) determinedBy = null;
        }
    }

    // ------------------------------------------------------------ constraints
    static abstract class Constraint {
        final Strength strength;

        Constraint(Strength strength) { this.strength = strength; }

        abstract boolean isInput();
        abstract boolean isSatisfied();
        abstract void addToGraph();
        abstract void removeFromGraph();
        abstract void chooseMethod(long mark);
        abstract void markInputs(long mark);
        abstract boolean inputsKnown(long mark);
        abstract Variable output();
        abstract void markUnsatisfied();
        abstract void recalculate();
        abstract void execute();

        void addConstraint(Planner planner) {
            addToGraph();
            planner.incrementalAdd(this);
        }

        void destroyConstraint(Planner planner) {
            if (isSatisfied()) planner.incrementalRemove(this);
            else removeFromGraph();
        }

        // Tries to satisfy this constraint; gives the constraint it overrode, or null.
        Constraint satisfy(long mark, Planner planner) {
            chooseMethod(mark);
            if (!isSatisfied()) {
                if (strength == Strength.REQUIRED) planner.failures++;
                return null;
            }
            markInputs(mark);
            Variable out = output();
            Constraint overridden = out.determinedBy;
            if (overridden != null) overridden.markUnsatisfied();
            out.determinedBy = this;
            if (!planner.addPropagate(this, mark)) planner.failures++;
            out.mark = mark;
            return overridden;
        }
    }

    static abstract class UnaryConstraint extends Constraint {
        final Variable myOutput;
        boolean satisfied = false;

        UnaryConstraint(Variable v, Strength strength) {
            super(strength);
            myOutput = v;
        }

        @Override boolean isInput() { return false; }
        @Override boolean isSatisfied() { return satisfied; }

        @Override void addToGraph() {
            myOutput.addConstraint(this);
            satisfied = false;
        }

        @Override void removeFromGraph() {
            myOutput.removeConstraint(this);
            satisfied = false;
        }

        @Override void chooseMethod(long mark) {
            satisfied = myOutput.mark != mark && strength.stronger(myOutput.walkStrength);
        }

        @Override void markInputs(long mark) { }
        @Override boolean inputsKnown(long mark) { return true; }
        @Override Variable output() { return myOutput; }
        @Override void markUnsatisfied() { satisfied = false; }

        @Override void recalculate() {
            myOutput.walkStrength = strength;
            myOutput.stay = !isInput();
            if (myOutput.stay) execute();
        }
    }

    static final class StayConstraint extends UnaryConstraint {
        StayConstraint(Variable v, Strength strength, Planner planner) {
            super(v, strength);
            addConstraint(planner);
        }

        @Override void execute() { }
    }

    static final class EditConstraint extends UnaryConstraint {
        EditConstraint(Variable v, Strength strength, Planner planner) {
            super(v, strength);
            addConstraint(planner);
        }

        @Override boolean isInput() { return true; }
        @Override void execute() { }
    }

    static abstract class BinaryConstraint extends Constraint {
        final Variable v1;
        final Variable v2;
        int direction = NONE;

        BinaryConstraint(Variable v1, Variable v2, Strength strength) {
            super(strength);
            this.v1 = v1;
            this.v2 = v2;
        }

        @Override boolean isInput() { return false; }
        @Override boolean isSatisfied() { return direction != NONE; }

        @Override void addToGraph() {
            v1.addConstraint(this);
            v2.addConstraint(this);
            direction = NONE;
        }

        @Override void removeFromGraph() {
            v1.removeConstraint(this);
            v2.removeConstraint(this);
            direction = NONE;
        }

        @Override void chooseMethod(long mark) {
            if (v1.mark == mark) {
                direction = (v2.mark != mark && strength.stronger(v2.walkStrength)) ? FORWARD : NONE;
                return;
            }
            if (v2.mark == mark) {
                direction = (v1.mark != mark && strength.stronger(v1.walkStrength)) ? BACKWARD : NONE;
                return;
            }
            if (v1.walkStrength.weaker(v2.walkStrength)) {
                direction = strength.stronger(v1.walkStrength) ? BACKWARD : NONE;
            } else {
                direction = strength.stronger(v2.walkStrength) ? FORWARD : NONE;
            }
        }

        @Override void markInputs(long mark) { input().mark = mark; }

        @Override boolean inputsKnown(long mark) {
            Variable in = input();
            return in.mark == mark || in.stay || in.determinedBy == null;
        }

        Variable input() { return direction == FORWARD ? v1 : v2; }
        @Override Variable output() { return direction == FORWARD ? v2 : v1; }
        @Override void markUnsatisfied() { direction = NONE; }

        @Override void recalculate() {
            Variable in = input();
            Variable out = output();
            out.walkStrength = strength.weakest(in.walkStrength);
            out.stay = in.stay;
            if (out.stay) execute();
        }
    }

    static final class EqualityConstraint extends BinaryConstraint {
        EqualityConstraint(Variable v1, Variable v2, Strength strength, Planner planner) {
            super(v1, v2, strength);
            addConstraint(planner);
        }

        @Override void execute() { output().value = input().value; }
    }

    static final class ScaleConstraint extends BinaryConstraint {
        final Variable scale;
        final Variable offset;

        ScaleConstraint(Variable src, Variable scale, Variable offset, Variable dest, Strength strength, Planner planner) {
            super(src, dest, strength);
            this.scale = scale;
            this.offset = offset;
            addConstraint(planner);
        }

        @Override void addToGraph() {
            super.addToGraph();
            scale.addConstraint(this);
            offset.addConstraint(this);
        }

        @Override void removeFromGraph() {
            super.removeFromGraph();
            scale.removeConstraint(this);
            offset.removeConstraint(this);
        }

        @Override void markInputs(long mark) {
            super.markInputs(mark);
            scale.mark = mark;
            offset.mark = mark;
        }

        @Override void execute() {
            if (direction == FORWARD) v2.value = v1.value * scale.value + offset.value;
            else v1.value = (v2.value - offset.value) / scale.value;
        }

        @Override void recalculate() {
            Variable in = input();
            Variable out = output();
            out.walkStrength = strength.weakest(in.walkStrength);
            out.stay = in.stay && scale.stay && offset.stay;
            if (out.stay) execute();
        }
    }

    // ------------------------------------------------------------ plans and the planner
    static final class Plan {
        final ArrayList<Constraint> constraints = new ArrayList<>();

        void addConstraint(Constraint c) { constraints.add(c); }

        void execute() {
            for (int i = 0; i < constraints.size(); i++) constraints.get(i).execute();
        }
    }

    static final class Planner {
        long currentMark = 0;
        long failures = 0;

        long newMark() {
            currentMark++;
            return currentMark;
        }

        void incrementalAdd(Constraint c) {
            long mark = newMark();
            Constraint overridden = c.satisfy(mark, this);
            while (overridden != null) overridden = overridden.satisfy(mark, this);
        }

        void incrementalRemove(Constraint c) {
            Variable out = c.output();
            c.markUnsatisfied();
            c.removeFromGraph();
            ArrayList<Constraint> unsatisfied = removePropagateFrom(out);
            Strength strength = Strength.REQUIRED;
            do {
                for (int i = 0; i < unsatisfied.size(); i++) {
                    Constraint u = unsatisfied.get(i);
                    if (u.strength == strength) incrementalAdd(u);
                }
                strength = strength.nextWeaker();
            } while (strength != Strength.WEAKEST);
        }

        Plan extractPlanFromConstraints(ArrayList<Constraint> constraints) {
            ArrayList<Constraint> sources = new ArrayList<>();
            for (int i = 0; i < constraints.size(); i++) {
                Constraint c = constraints.get(i);
                if (c.isInput() && c.isSatisfied()) sources.add(c);
            }
            return makePlan(sources);
        }

        Plan makePlan(ArrayList<Constraint> sources) {
            long mark = newMark();
            Plan plan = new Plan();
            ArrayList<Constraint> todo = sources;
            while (todo.size() > 0) {
                Constraint c = todo.remove(0);
                if (c.output().mark != mark && c.inputsKnown(mark)) {
                    plan.addConstraint(c);
                    c.output().mark = mark;
                    addConstraintsConsumingTo(c.output(), todo);
                }
            }
            return plan;
        }

        boolean addPropagate(Constraint c, long mark) {
            ArrayList<Constraint> todo = new ArrayList<>();
            todo.add(c);
            while (todo.size() > 0) {
                Constraint d = todo.remove(0);
                if (d.output().mark == mark) {
                    incrementalRemove(c);
                    return false;
                }
                d.recalculate();
                addConstraintsConsumingTo(d.output(), todo);
            }
            return true;
        }

        ArrayList<Constraint> removePropagateFrom(Variable out) {
            out.determinedBy = null;
            out.walkStrength = Strength.WEAKEST;
            out.stay = true;
            ArrayList<Constraint> unsatisfied = new ArrayList<>();
            ArrayList<Variable> todo = new ArrayList<>();
            todo.add(out);
            while (todo.size() > 0) {
                Variable v = todo.remove(0);
                for (int i = 0; i < v.constraints.size(); i++) {
                    Constraint c = v.constraints.get(i);
                    if (!c.isSatisfied()) unsatisfied.add(c);
                }
                Constraint determining = v.determinedBy;
                for (int i = 0; i < v.constraints.size(); i++) {
                    Constraint next = v.constraints.get(i);
                    if (next != determining && next.isSatisfied()) {
                        next.recalculate();
                        todo.add(next.output());
                    }
                }
            }
            return unsatisfied;
        }

        void addConstraintsConsumingTo(Variable v, ArrayList<Constraint> coll) {
            Constraint determining = v.determinedBy;
            for (int i = 0; i < v.constraints.size(); i++) {
                Constraint c = v.constraints.get(i);
                if (c != determining && c.isSatisfied()) coll.add(c);
            }
        }
    }

    // ------------------------------------------------------------ the two tests
    // A chain of n + 1 variables held equal by required constraints, a stay on the last and an edit on the first:
    // what is put into the first must arrive in the last.
    static long chainTest(int n) {
        Planner planner = new Planner();
        Variable prev = null;
        Variable first = null;
        Variable last = null;
        for (int i = 0; i <= n; i++) {
            Variable v = new Variable(0);
            if (prev != null) new EqualityConstraint(prev, v, Strength.REQUIRED, planner);
            if (i == 0) first = v;
            if (i == n) last = v;
            prev = v;
        }
        new StayConstraint(last, Strength.STRONG_DEFAULT, planner);
        EditConstraint edit = new EditConstraint(first, Strength.PREFERRED, planner);
        ArrayList<Constraint> edits = new ArrayList<>();
        edits.add(edit);
        Plan plan = planner.extractPlanFromConstraints(edits);
        long sum = 0;
        for (int i = 0; i < 100; i++) {
            first.value = i;
            plan.execute();
            sum += last.value;
        }
        edit.destroyConstraint(planner);
        return sum - planner.failures;
    }

    static void change(Variable v, long newValue, Planner planner) {
        EditConstraint edit = new EditConstraint(v, Strength.PREFERRED, planner);
        ArrayList<Constraint> edits = new ArrayList<>();
        edits.add(edit);
        Plan plan = planner.extractPlanFromConstraints(edits);
        for (int i = 0; i < 10; i++) {
            v.value = newValue;
            plan.execute();
        }
        edit.destroyConstraint(planner);
    }

    // n pairs with dst = src * scale + offset: a change of a src moves its dst, a change of a dst moves its src,
    // and a change of the scale or of the offset moves every dst.
    static long projectionTest(int n) {
        Planner planner = new Planner();
        Variable scale = new Variable(10);
        Variable offset = new Variable(1000);
        Variable src = null;
        Variable dst = null;
        ArrayList<Variable> dests = new ArrayList<>();
        for (int i = 0; i < n; i++) {
            src = new Variable(i);
            dst = new Variable(i);
            dests.add(dst);
            new StayConstraint(src, Strength.NORMAL, planner);
            new ScaleConstraint(src, scale, offset, dst, Strength.REQUIRED, planner);
        }
        long sum = 0;
        change(src, 17, planner);
        sum += dst.value;
        change(dst, 1050, planner);
        sum += src.value;
        change(scale, 5, planner);
        for (int i = 0; i < n - 1; i++) sum += dests.get(i).value;
        change(offset, 2000, planner);
        for (int i = 0; i < n - 1; i++) sum += dests.get(i).value;
        return sum - planner.failures;
    }

    static long oneRound() {
        long sum = 0;
        for (int n = 0; n < RUNS; n++) sum = chainTest(SIZE) + projectionTest(SIZE);
        return sum * RUNS;
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound();
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
