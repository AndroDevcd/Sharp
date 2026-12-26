// json (Are We Fast Yet): a recursive-descent JSON parser written in the language itself. A JSON text of about
// 100 KB is built once at start-up by a fixed generator (nested objects and arrays, strings with escapes, whole
// numbers, decimals, true / false / null); a round parses it 200 times into a tree of values and walks every tree.
// The result is a number counted from the tree of the last parse (objects, arrays, text lengths, numbers, names
// found again through each object's hash table) plus the length of the text.
'use strict';
const PARSES = 200;
const ITEMS = 400;
const MAX_DEPTH = 4;

// ---------------------------------------------------------------- the text that is parsed

const WORDS = ['alpha', 'beta', 'gamma', 'delta', 'epsilon', 'zeta', 'eta', 'theta'];

const FRAGMENTS = [
    'plain text', 'with \\"quotes\\"', 'line\\nbreak', 'tab\\tstop',
    'back\\\\slash', 'sol\\/idus', 'uni\\u0041code', 'form\\ffeed\\bback\\rreturn'
];

let seed = 74755;

function nextRandom() {
    seed = ((seed * 1309) + 13849) & 65535;
    return seed;
}

function generateString(out) {
    out.push('"');
    const count = 1 + nextRandom() % 3;
    for (let i = 0; i < count; i++) {
        if (i > 0) out.push(' ');
        out.push(FRAGMENTS[nextRandom() % 8]);
    }
    out.push('"');
}

function generateNumber(out) {
    const kind = nextRandom() % 4;
    if (kind === 0) {
        out.push(String(nextRandom()));
    } else if (kind === 1) {
        out.push('-');
        out.push(String(nextRandom()));
    } else if (kind === 2) {
        out.push(String(nextRandom()));
        out.push('.');
        out.push(String(nextRandom() % 1000));
    } else {
        out.push(String(nextRandom() % 100));
        out.push('.');
        out.push(String(nextRandom() % 10));
        if (nextRandom() % 2 === 0) out.push('e'); else out.push('E-');
        out.push(String(nextRandom() % 20));
    }
}

function generateObject(out, depth) {
    out.push('{');
    const count = nextRandom() % 6;
    for (let i = 0; i < count; i++) {
        if (i > 0) out.push(',');
        out.push('\n');
        for (let s = 0; s <= depth; s++) out.push(' ');
        out.push('"');
        out.push(WORDS[nextRandom() % 8]);
        out.push(String(i));
        out.push('": ');
        generateValue(out, depth + 1);
    }
    if (count > 0) {
        out.push('\n');
        for (let s = 0; s < depth; s++) out.push(' ');
    }
    out.push('}');
}

function generateArray(out, depth) {
    out.push('[');
    const count = nextRandom() % 7;
    for (let i = 0; i < count; i++) {
        if (i > 0) out.push(', ');
        generateValue(out, depth + 1);
    }
    out.push(']');
}

function generateValue(out, depth) {
    const kind = nextRandom() % 12;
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
    } else if (kind === 10) {
        if (nextRandom() % 2 === 0) out.push('true'); else out.push('false');
    } else {
        out.push('null');
    }
}

function generateText() {
    const out = [];
    out.push('{"head": {"kind": "generated", "version": 3, "ready": true},\n "operations": [');
    for (let i = 0; i < ITEMS; i++) {
        if (i > 0) out.push(',\n  ');
        generateObject(out, 2);
        out.push(', ');
        generateValue(out, 1);
    }
    out.push(']}\n');
    return out.join('');
}

// ---------------------------------------------------------------- the values

class Counter {
    constructor() {
        this.objects = 0;
        this.arrays = 0;
        this.strings = 0;
        this.stringChars = 0;
        this.numbers = 0;
        this.numberChars = 0;
        this.nameChars = 0;
        this.found = 0;
        this.trues = 0;
        this.falses = 0;
        this.nulls = 0;
    }
}

class JsonValue {
    count(counter) { throw new Error('not implemented'); }
}

// JsonLiteral: null, true, false (one of each)
class JsonLiteral extends JsonValue {
    constructor(value) {
        super();
        this.value = value;
        this.isNull = value === 'null';
        this.isTrue = value === 'true';
        this.isFalse = value === 'false';
    }

    count(counter) {
        if (this.isTrue) counter.trues++;
        else if (this.isFalse) counter.falses++;
        else counter.nulls++;
    }
}

const LITERAL_NULL = new JsonLiteral('null');
const LITERAL_TRUE = new JsonLiteral('true');
const LITERAL_FALSE = new JsonLiteral('false');

class JsonString extends JsonValue {
    constructor(string) {
        super();
        this.string = string;
    }

    count(counter) {
        counter.strings++;
        counter.stringChars += this.string.length;
    }
}

// JsonNumber: keeps the text of the number
class JsonNumber extends JsonValue {
    constructor(string) {
        super();
        this.string = string;
    }

    count(counter) {
        counter.numbers++;
        counter.numberChars += this.string.length;
    }
}

class JsonArray extends JsonValue {
    constructor() {
        super();
        this.values = [];
    }

    add(value) { this.values.push(value); }

    count(counter) {
        counter.arrays++;
        for (let i = 0; i < this.values.length; i++) this.values[i].count(counter);
    }
}

// HashIndexTable: from the hash of a name to the place of the member, for the first 255 members
function stringHash(text) {
    let hash = 0;
    for (let i = 0; i < text.length; i++) hash = (hash * 31 + text.charCodeAt(i)) & 16777215;
    return hash;
}

function hashSlotFor(name) {
    return stringHash(name) & 31;
}

class HashIndexTable {
    constructor() {
        this.hashTable = new Array(32).fill(0);
    }

    add(name, index) {
        const slot = hashSlotFor(name);
        if (index < 255) {
            this.hashTable[slot] = index + 1;
        } else {
            this.hashTable[slot] = 0;
        }
    }

    get(name) {
        const slot = hashSlotFor(name);
        return this.hashTable[slot] - 1;
    }
}

class JsonObject extends JsonValue {
    constructor() {
        super();
        this.names = [];
        this.values = [];
        this.table = new HashIndexTable();
    }

    add(name, value) {
        this.table.add(name, this.names.length);
        this.names.push(name);
        this.values.push(value);
    }

    indexOf(name) {
        const index = this.table.get(name);
        if (index !== -1 && name === this.names[index]) return index;
        for (let i = this.names.length - 1; i >= 0; i--) {
            if (name === this.names[i]) return i;
        }
        return -1;
    }

    get(name) {
        const index = this.indexOf(name);
        return index === -1 ? null : this.values[index];
    }

    count(counter) {
        counter.objects++;
        for (let i = 0; i < this.names.length; i++) {
            const name = this.names[i];
            const value = this.values[i];
            counter.nameChars += name.length;
            if (this.get(name) === value) counter.found++;
            value.count(counter);
        }
    }
}

// ---------------------------------------------------------------- the parser

const QUOTE = 34, BACKSLASH = 92, SLASH = 47, NEWLINE = 10, SPACE = 32, TAB = 9, RETURN = 13;
const ZERO = 48, NINE = 57, LOWER_A = 97, LOWER_F = 102, UPPER_A = 65, UPPER_F = 70;
const MINUS = 45, PLUS = 43, DOT = 46, COMMA = 44, COLON = 58;
const OPEN_BRACKET = 91, CLOSE_BRACKET = 93, OPEN_BRACE = 123, CLOSE_BRACE = 125;
const LOWER_B = 98, LOWER_E = 101, UPPER_E = 69, LOWER_L = 108, LOWER_N = 110, LOWER_R = 114;
const LOWER_S = 115, LOWER_T = 116, LOWER_U = 117;

function hexValue(ch) {
    if (ch >= ZERO && ch <= NINE) return ch - ZERO;
    if (ch >= LOWER_A && ch <= LOWER_F) return ch - LOWER_A + 10;
    return ch - UPPER_A + 10;
}

class Parser {
    constructor(input) {
        this.input = input;
        this.length = input.length;
        this.index = -1;
        this.line = 1;
        this.column = 0;
        this.current = -1;              // the character at index, -1 at the end of the text
        this.captureBuffer = '';
        this.captureStart = -1;
    }

    expected(what) {
        return new Error('Expected ' + what + ' at ' + this.line + ':' + (this.index - this.column));
    }

    read() {
        if (this.current === NEWLINE) {
            this.line++;
            this.column = this.index;
        }
        this.index++;
        if (this.index < this.length) {
            this.current = this.input.charCodeAt(this.index);
        } else {
            this.current = -1;
        }
    }

    readChar(ch) {
        if (this.current !== ch) return false;
        this.read();
        return true;
    }

    readRequiredChar(ch) {
        if (!this.readChar(ch)) throw this.expected("'" + String.fromCharCode(ch) + "'");
    }

    isWhiteSpace() {
        return this.current === SPACE || this.current === TAB || this.current === NEWLINE || this.current === RETURN;
    }

    isDigit() {
        return this.current >= ZERO && this.current <= NINE;
    }

    isHexDigit() {
        return (this.current >= ZERO && this.current <= NINE) || (this.current >= LOWER_A && this.current <= LOWER_F)
            || (this.current >= UPPER_A && this.current <= UPPER_F);
    }

    isEndOfText() {
        return this.current === -1;
    }

    skipWhiteSpace() {
        while (this.isWhiteSpace()) this.read();
    }

    readDigit() {
        if (!this.isDigit()) return false;
        this.read();
        return true;
    }

    startCapture() {
        this.captureStart = this.index;
    }

    pauseCapture() {
        this.captureBuffer += this.input.substring(this.captureStart, this.index);
        this.captureStart = -1;
    }

    endCapture() {
        let captured;
        if (this.captureBuffer === '') {
            captured = this.input.substring(this.captureStart, this.index);
        } else {
            this.captureBuffer += this.input.substring(this.captureStart, this.index);
            captured = this.captureBuffer;
            this.captureBuffer = '';
        }
        this.captureStart = -1;
        return captured;
    }

    readEscape() {
        this.read();
        switch (this.current) {
            case QUOTE:
            case SLASH:
            case BACKSLASH:
                this.captureBuffer += String.fromCharCode(this.current);
                break;
            case LOWER_B:
                this.captureBuffer += '\b';
                break;
            case LOWER_F:
                this.captureBuffer += '\f';
                break;
            case LOWER_N:
                this.captureBuffer += '\n';
                break;
            case LOWER_R:
                this.captureBuffer += '\r';
                break;
            case LOWER_T:
                this.captureBuffer += '\t';
                break;
            case LOWER_U: {
                let code = 0;
                for (let i = 0; i < 4; i++) {
                    this.read();
                    if (!this.isHexDigit()) throw this.expected('hexadecimal digit');
                    code = code * 16 + hexValue(this.current);
                }
                this.captureBuffer += String.fromCharCode(code);
                break;
            }
            default:
                throw this.expected('valid escape sequence');
        }
        this.read();
    }

    readStringInternal() {
        this.read();
        this.startCapture();
        while (this.current !== QUOTE) {
            if (this.current === BACKSLASH) {
                this.pauseCapture();
                this.readEscape();
                this.startCapture();
            } else if (this.current === -1) {
                throw this.expected('valid string character');
            } else {
                this.read();
            }
        }
        const string = this.endCapture();
        this.read();
        return string;
    }

    readString() {
        return new JsonString(this.readStringInternal());
    }

    readName() {
        if (this.current !== QUOTE) throw this.expected('name');
        return this.readStringInternal();
    }

    readNull() {
        this.read();
        this.readRequiredChar(LOWER_U);
        this.readRequiredChar(LOWER_L);
        this.readRequiredChar(LOWER_L);
        return LITERAL_NULL;
    }

    readTrue() {
        this.read();
        this.readRequiredChar(LOWER_R);
        this.readRequiredChar(LOWER_U);
        this.readRequiredChar(LOWER_E);
        return LITERAL_TRUE;
    }

    readFalse() {
        this.read();
        this.readRequiredChar(LOWER_A);
        this.readRequiredChar(LOWER_L);
        this.readRequiredChar(LOWER_S);
        this.readRequiredChar(LOWER_E);
        return LITERAL_FALSE;
    }

    readFraction() {
        if (!this.readChar(DOT)) return false;
        if (!this.readDigit()) throw this.expected('digit');
        while (this.readDigit()) { }
        return true;
    }

    readExponent() {
        if (!this.readChar(LOWER_E) && !this.readChar(UPPER_E)) return false;
        if (!this.readChar(PLUS)) this.readChar(MINUS);
        if (!this.readDigit()) throw this.expected('digit');
        while (this.readDigit()) { }
        return true;
    }

    readNumber() {
        this.startCapture();
        this.readChar(MINUS);
        const firstDigit = this.current;
        if (!this.readDigit()) throw this.expected('digit');
        if (firstDigit !== ZERO) {
            while (this.readDigit()) { }
        }
        this.readFraction();
        this.readExponent();
        return new JsonNumber(this.endCapture());
    }

    readArray() {
        this.read();
        const array = new JsonArray();
        this.skipWhiteSpace();
        if (this.readChar(CLOSE_BRACKET)) return array;
        do {
            this.skipWhiteSpace();
            array.add(this.readValue());
            this.skipWhiteSpace();
        } while (this.readChar(COMMA));
        if (!this.readChar(CLOSE_BRACKET)) throw this.expected("',' or ']'");
        return array;
    }

    readObject() {
        this.read();
        const object = new JsonObject();
        this.skipWhiteSpace();
        if (this.readChar(CLOSE_BRACE)) return object;
        do {
            this.skipWhiteSpace();
            const name = this.readName();
            this.skipWhiteSpace();
            if (!this.readChar(COLON)) throw this.expected("':'");
            this.skipWhiteSpace();
            object.add(name, this.readValue());
            this.skipWhiteSpace();
        } while (this.readChar(COMMA));
        if (!this.readChar(CLOSE_BRACE)) throw this.expected("',' or '}'");
        return object;
    }

    readValue() {
        switch (this.current) {
            case LOWER_N:
                return this.readNull();
            case LOWER_T:
                return this.readTrue();
            case LOWER_F:
                return this.readFalse();
            case QUOTE:
                return this.readString();
            case OPEN_BRACKET:
                return this.readArray();
            case OPEN_BRACE:
                return this.readObject();
            case MINUS:
            case 48: case 49: case 50: case 51: case 52:
            case 53: case 54: case 55: case 56: case 57:
                return this.readNumber();
            default:
                throw this.expected('value');
        }
    }

    parse() {
        this.read();
        this.skipWhiteSpace();
        const result = this.readValue();
        this.skipWhiteSpace();
        if (!this.isEndOfText()) throw new Error('Unexpected character');
        return result;
    }
}

// ---------------------------------------------------------------- the round

function oneRound(text) {
    let result = 0;
    for (let n = 0; n < PARSES; n++) {
        const parser = new Parser(text);
        const root = parser.parse();
        const counter = new Counter();
        root.count(counter);
        result = counter.objects * 1000003 + counter.arrays * 1009 + counter.strings * 101 + counter.stringChars
            + counter.numbers * 103 + counter.numberChars * 17 + counter.nameChars * 3 + counter.found * 11
            + counter.trues * 5 + counter.falses * 7 + counter.nulls * 13 + parser.length;
    }
    return result;
}

const rounds = process.argv.length > 2 ? parseInt(process.argv[2], 10) : 1;
const text = generateText();
let result = 0;
for (let r = 1; r <= rounds; r++) {
    const started = process.hrtime.bigint();
    result = oneRound(text);
    console.log('round ' + r + ': ' + (process.hrtime.bigint() - started) / 1000n);
}
console.log('result: ' + result);
