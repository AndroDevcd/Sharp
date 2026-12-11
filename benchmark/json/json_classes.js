// JSON for classes: what json_classes.sharp does, in JavaScript (Node): JSON.stringify of an
// object, and JSON.parse followed by making the classes - a parsed object is not an `order` yet.

class Address { constructor() { this.street = ""; this.city = ""; this.zip = 0; } }
class Line { constructor() { this.product = 0; this.title = ""; this.count = 0; this.price = 0; } }
class Order {
    constructor() {
        this.id = 0; this.customer = ""; this.note = null; this.isGift = false; this.total = 0;
        this.status = "open"; this.shipTo = new Address(); this.lines = []; this.tags = [];
    }
    toJson() {
        return JSON.stringify({
            order_id: this.id, customer: this.customer, note: this.note, is_gift: this.isGift, total: this.total,
            status: this.status,
            ship_to: { street: this.shipTo.street, city: this.shipTo.city, zip: this.shipTo.zip },
            lines: this.lines.map(l => ({ product_id: l.product, title: l.title, count: l.count, price: l.price })),
            tags: this.tags,
        });
    }
    static fromJson(text) {
        const v = JSON.parse(text);
        const made = new Order();
        made.id = v.order_id; made.customer = v.customer; made.note = v.note; made.isGift = v.is_gift;
        made.total = v.total; made.status = v.status;
        made.shipTo.street = v.ship_to.street; made.shipTo.city = v.ship_to.city; made.shipTo.zip = v.ship_to.zip;
        for (const l of v.lines) {
            const one = new Line();
            one.product = l.product_id; one.title = l.title; one.count = l.count; one.price = l.price;
            made.lines.push(one);
        }
        made.tags = v.tags;
        return made;
    }
}

const made = new Order();
made.id = 100234; made.customer = "Ana Maria Lopez"; made.isGift = true; made.total = 148.75; made.status = "paid";
made.shipTo.street = "12 Main Street"; made.shipTo.city = "Springfield"; made.shipTo.zip = 62704;
for (let i = 0; i < 5; i++) {
    const one = new Line();
    one.product = 5000 + i; one.title = 'A product with a "quoted" name ' + i; one.count = i + 1; one.price = 9.95 + i;
    made.lines.push(one);
}
made.tags.push("priority", "web");

const rounds = 200000;
const text = made.toJson();
for (let i = 0; i < 20000; i++) { made.toJson(); Order.fromJson(text); }

let check = 0;
let started = process.hrtime.bigint();
for (let i = 0; i < rounds; i++) { check += made.toJson().length; }
const wrote = Number(process.hrtime.bigint() - started) / rounds;

let sum = 0;
started = process.hrtime.bigint();
for (let i = 0; i < rounds; i++) { sum += Order.fromJson(text).lines.length; }
const read = Number(process.hrtime.bigint() - started) / rounds;

console.log("bytes " + text.length);
console.log("write " + Math.round(wrote) + " ns " + check);
console.log("read " + Math.round(read) + " ns " + sum);
