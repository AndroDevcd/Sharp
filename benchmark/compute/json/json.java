// json (Are We Fast Yet): a recursive-descent JSON parser written in the language itself. A JSON text of about
// 100 KB is built once at start-up by a fixed generator (nested objects and arrays, strings with escapes, whole
// numbers, decimals, true / false / null); a round parses it 200 times into a tree of values and walks every tree.
// The result is a number counted from the tree of the last parse (objects, arrays, text lengths, numbers, names
// found again through each object's hash table) plus the length of the text.
import java.util.ArrayList;

public class json {
    static final int PARSES = 200;
    static final int ITEMS = 400;
    static final int MAX_DEPTH = 4;

    // ---------------------------------------------------------------- the text that is parsed

    static final String[] WORDS = { "alpha", "beta", "gamma", "delta", "epsilon", "zeta", "eta", "theta" };

    static final String[] FRAGMENTS = {
        "plain text", "with \\\"quotes\\\"", "line\\nbreak", "tab\\tstop",
        "back\\\\slash", "sol\\/idus", "uni\\u0041code", "form\\ffeed\\bback\\rreturn"
    };

    static long seed = 74755;

    static long nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    static void generateString(StringBuilder out) {
        out.append('"');
        long count = 1 + nextRandom() % 3;
        for (long i = 0; i < count; i++) {
            if (i > 0) out.append(' ');
            out.append(FRAGMENTS[(int) (nextRandom() % 8)]);
        }
        out.append('"');
    }

    static void generateNumber(StringBuilder out) {
        long kind = nextRandom() % 4;
        if (kind == 0) {
            out.append(nextRandom());
        } else if (kind == 1) {
            out.append('-');
            out.append(nextRandom());
        } else if (kind == 2) {
            out.append(nextRandom());
            out.append('.');
            out.append(nextRandom() % 1000);
        } else {
            out.append(nextRandom() % 100);
            out.append('.');
            out.append(nextRandom() % 10);
            if (nextRandom() % 2 == 0) out.append("e"); else out.append("E-");
            out.append(nextRandom() % 20);
        }
    }

    static void generateObject(StringBuilder out, long depth) {
        out.append('{');
        long count = nextRandom() % 6;
        for (long i = 0; i < count; i++) {
            if (i > 0) out.append(',');
            out.append('\n');
            for (long s = 0; s <= depth; s++) out.append(' ');
            out.append('"');
            out.append(WORDS[(int) (nextRandom() % 8)]);
            out.append(i);
            out.append("\": ");
            generateValue(out, depth + 1);
        }
        if (count > 0) {
            out.append('\n');
            for (long s = 0; s < depth; s++) out.append(' ');
        }
        out.append('}');
    }

    static void generateArray(StringBuilder out, long depth) {
        out.append('[');
        long count = nextRandom() % 7;
        for (long i = 0; i < count; i++) {
            if (i > 0) out.append(", ");
            generateValue(out, depth + 1);
        }
        out.append(']');
    }

    static void generateValue(StringBuilder out, long depth) {
        long kind = nextRandom() % 12;
        if (kind < 5) {
            if (depth < MAX_DEPTH) {
                if (kind < 3) generateObject(out, depth); else generateArray(out, depth);
            } else {
                if (kind < 3) generateString(out); else generateNumber(out);
            }
        } else if (kind < 8) {
            generateString(out);
        } else if (kind < 10) {
            generateNumber(out);
        } else if (kind == 10) {
            if (nextRandom() % 2 == 0) out.append("true"); else out.append("false");
        } else {
            out.append("null");
        }
    }

    static String generateText() {
        StringBuilder out = new StringBuilder();
        out.append("{\"head\": {\"kind\": \"generated\", \"version\": 3, \"ready\": true},\n \"operations\": [");
        for (long i = 0; i < ITEMS; i++) {
            if (i > 0) out.append(",\n  ");
            generateObject(out, 2);
            out.append(", ");
            generateValue(out, 1);
        }
        out.append("]}\n");
        return out.toString();
    }

    // ---------------------------------------------------------------- the values

    static final class Counter {
        long objects, arrays, strings, stringChars, numbers, numberChars, nameChars, found, trues, falses, nulls;
    }

    static abstract class JsonValue {
        abstract void count(Counter counter);
    }

    // JsonLiteral: null, true, false (one of each)
    static final class JsonLiteral extends JsonValue {
        static final JsonLiteral NULL = new JsonLiteral("null");
        static final JsonLiteral TRUE = new JsonLiteral("true");
        static final JsonLiteral FALSE = new JsonLiteral("false");

        final String value;
        final boolean isNull, isTrue, isFalse;

        JsonLiteral(String value) {
            this.value = value;
            isNull = "null".equals(value);
            isTrue = "true".equals(value);
            isFalse = "false".equals(value);
        }

        @Override
        void count(Counter counter) {
            if (isTrue) counter.trues++;
            else if (isFalse) counter.falses++;
            else counter.nulls++;
        }
    }

    static final class JsonString extends JsonValue {
        final String string;

        JsonString(String string) { this.string = string; }

        @Override
        void count(Counter counter) {
            counter.strings++;
            counter.stringChars += string.length();
        }
    }

    // JsonNumber: keeps the text of the number
    static final class JsonNumber extends JsonValue {
        final String string;

        JsonNumber(String string) { this.string = string; }

        @Override
        void count(Counter counter) {
            counter.numbers++;
            counter.numberChars += string.length();
        }
    }

    static final class JsonArray extends JsonValue {
        final ArrayList<JsonValue> values = new ArrayList<>();

        void add(JsonValue value) { values.add(value); }

        @Override
        void count(Counter counter) {
            counter.arrays++;
            for (int i = 0; i < values.size(); i++) values.get(i).count(counter);
        }
    }

    // HashIndexTable: from the hash of a name to the place of the member, for the first 255 members
    static final class HashIndexTable {
        final long[] hashTable = new long[32];

        static long stringHash(String text) {
            long hash = 0;
            for (int i = 0; i < text.length(); i++) hash = (hash * 31 + text.charAt(i)) & 16777215;
            return hash;
        }

        static int hashSlotFor(String name) {
            return (int) (stringHash(name) & 31);
        }

        void add(String name, long index) {
            int slot = hashSlotFor(name);
            if (index < 255) {
                hashTable[slot] = index + 1;
            } else {
                hashTable[slot] = 0;
            }
        }

        long get(String name) {
            int slot = hashSlotFor(name);
            return hashTable[slot] - 1;
        }
    }

    static final class JsonObject extends JsonValue {
        final ArrayList<String> names = new ArrayList<>();
        final ArrayList<JsonValue> values = new ArrayList<>();
        final HashIndexTable table = new HashIndexTable();

        void add(String name, JsonValue value) {
            table.add(name, names.size());
            names.add(name);
            values.add(value);
        }

        int indexOf(String name) {
            int index = (int) table.get(name);
            if (index != -1 && name.equals(names.get(index))) return index;
            for (int i = names.size() - 1; i >= 0; i--) {
                if (name.equals(names.get(i))) return i;
            }
            return -1;
        }

        JsonValue get(String name) {
            int index = indexOf(name);
            return index == -1 ? null : values.get(index);
        }

        @Override
        void count(Counter counter) {
            counter.objects++;
            for (int i = 0; i < names.size(); i++) {
                String name = names.get(i);
                JsonValue value = values.get(i);
                counter.nameChars += name.length();
                if (get(name) == value) counter.found++;
                value.count(counter);
            }
        }
    }

    // ---------------------------------------------------------------- the parser

    static final class Parser {
        final String input;
        final int length;
        int index;
        int line;
        int column;
        int current;                    // the character at index, -1 at the end of the text
        String captureBuffer;
        int captureStart;

        Parser(String input) {
            this.input = input;
            length = input.length();
            index = -1;
            line = 1;
            column = 0;
            current = -1;
            captureBuffer = "";
            captureStart = -1;
        }

        RuntimeException expected(String what) {
            return new RuntimeException("Expected " + what + " at " + line + ":" + (index - column));
        }

        void read() {
            if (current == '\n') {
                line++;
                column = index;
            }
            index++;
            if (index < length) {
                current = input.charAt(index);
            } else {
                current = -1;
            }
        }

        boolean readChar(int ch) {
            if (current != ch) return false;
            read();
            return true;
        }

        void readRequiredChar(int ch) {
            if (!readChar(ch)) throw expected("'" + (char) ch + "'");
        }

        boolean isWhiteSpace() {
            return current == ' ' || current == '\t' || current == '\n' || current == '\r';
        }

        boolean isDigit() {
            return current >= '0' && current <= '9';
        }

        boolean isHexDigit() {
            return (current >= '0' && current <= '9') || (current >= 'a' && current <= 'f')
                || (current >= 'A' && current <= 'F');
        }

        boolean isEndOfText() {
            return current == -1;
        }

        void skipWhiteSpace() {
            while (isWhiteSpace()) read();
        }

        boolean readDigit() {
            if (!isDigit()) return false;
            read();
            return true;
        }

        void startCapture() {
            captureStart = index;
        }

        void pauseCapture() {
            captureBuffer += input.substring(captureStart, index);
            captureStart = -1;
        }

        String endCapture() {
            String captured;
            if (captureBuffer.isEmpty()) {
                captured = input.substring(captureStart, index);
            } else {
                captureBuffer += input.substring(captureStart, index);
                captured = captureBuffer;
                captureBuffer = "";
            }
            captureStart = -1;
            return captured;
        }

        static long hexValue(int ch) {
            if (ch >= '0' && ch <= '9') return ch - '0';
            if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
            return ch - 'A' + 10;
        }

        void readEscape() {
            read();
            switch (current) {
                case '"':
                case '/':
                case '\\':
                    captureBuffer += (char) current;
                    break;
                case 'b':
                    captureBuffer += '\b';
                    break;
                case 'f':
                    captureBuffer += '\f';
                    break;
                case 'n':
                    captureBuffer += '\n';
                    break;
                case 'r':
                    captureBuffer += '\r';
                    break;
                case 't':
                    captureBuffer += '\t';
                    break;
                case 'u': {
                    long code = 0;
                    for (int i = 0; i < 4; i++) {
                        read();
                        if (!isHexDigit()) throw expected("hexadecimal digit");
                        code = code * 16 + hexValue(current);
                    }
                    captureBuffer += (char) code;
                    break;
                }
                default:
                    throw expected("valid escape sequence");
            }
            read();
        }

        String readStringInternal() {
            read();
            startCapture();
            while (current != '"') {
                if (current == '\\') {
                    pauseCapture();
                    readEscape();
                    startCapture();
                } else if (current == -1) {
                    throw expected("valid string character");
                } else {
                    read();
                }
            }
            String string = endCapture();
            read();
            return string;
        }

        JsonValue readString() {
            return new JsonString(readStringInternal());
        }

        String readName() {
            if (current != '"') throw expected("name");
            return readStringInternal();
        }

        JsonValue readNull() {
            read();
            readRequiredChar('u');
            readRequiredChar('l');
            readRequiredChar('l');
            return JsonLiteral.NULL;
        }

        JsonValue readTrue() {
            read();
            readRequiredChar('r');
            readRequiredChar('u');
            readRequiredChar('e');
            return JsonLiteral.TRUE;
        }

        JsonValue readFalse() {
            read();
            readRequiredChar('a');
            readRequiredChar('l');
            readRequiredChar('s');
            readRequiredChar('e');
            return JsonLiteral.FALSE;
        }

        boolean readFraction() {
            if (!readChar('.')) return false;
            if (!readDigit()) throw expected("digit");
            while (readDigit()) { }
            return true;
        }

        boolean readExponent() {
            if (!readChar('e') && !readChar('E')) return false;
            if (!readChar('+')) readChar('-');
            if (!readDigit()) throw expected("digit");
            while (readDigit()) { }
            return true;
        }

        JsonValue readNumber() {
            startCapture();
            readChar('-');
            int firstDigit = current;
            if (!readDigit()) throw expected("digit");
            if (firstDigit != '0') {
                while (readDigit()) { }
            }
            readFraction();
            readExponent();
            return new JsonNumber(endCapture());
        }

        JsonValue readArray() {
            read();
            JsonArray array = new JsonArray();
            skipWhiteSpace();
            if (readChar(']')) return array;
            do {
                skipWhiteSpace();
                array.add(readValue());
                skipWhiteSpace();
            } while (readChar(','));
            if (!readChar(']')) throw expected("',' or ']'");
            return array;
        }

        JsonValue readObject() {
            read();
            JsonObject object = new JsonObject();
            skipWhiteSpace();
            if (readChar('}')) return object;
            do {
                skipWhiteSpace();
                String name = readName();
                skipWhiteSpace();
                if (!readChar(':')) throw expected("':'");
                skipWhiteSpace();
                object.add(name, readValue());
                skipWhiteSpace();
            } while (readChar(','));
            if (!readChar('}')) throw expected("',' or '}'");
            return object;
        }

        JsonValue readValue() {
            switch (current) {
                case 'n':
                    return readNull();
                case 't':
                    return readTrue();
                case 'f':
                    return readFalse();
                case '"':
                    return readString();
                case '[':
                    return readArray();
                case '{':
                    return readObject();
                case '-':
                case '0': case '1': case '2': case '3': case '4':
                case '5': case '6': case '7': case '8': case '9':
                    return readNumber();
                default:
                    throw expected("value");
            }
        }

        JsonValue parse() {
            read();
            skipWhiteSpace();
            JsonValue result = readValue();
            skipWhiteSpace();
            if (!isEndOfText()) throw new RuntimeException("Unexpected character");
            return result;
        }
    }

    // ---------------------------------------------------------------- the round

    static long oneRound(String text) {
        long result = 0;
        for (int n = 0; n < PARSES; n++) {
            Parser parser = new Parser(text);
            JsonValue root = parser.parse();
            Counter counter = new Counter();
            root.count(counter);
            result = counter.objects * 1000003 + counter.arrays * 1009 + counter.strings * 101 + counter.stringChars
                + counter.numbers * 103 + counter.numberChars * 17 + counter.nameChars * 3 + counter.found * 11
                + counter.trues * 5 + counter.falses * 7 + counter.nulls * 13 + parser.length;
        }
        return result;
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        String text = generateText();
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound(text);
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
