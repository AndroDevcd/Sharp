// What public.sharp does - a few calls to jsonplaceholder.typicode.com over HTTPS - with Node's
// fetch.   node public.js <rounds>
const BASE = "https://jsonplaceholder.typicode.com";

class Person { constructor(v) { this.id = v.id; this.name = v.name; this.username = v.username; this.email = v.email; } }
class Post { constructor(v) { this.user = v.userId; this.id = v.id; this.title = v.title; this.body = v.body; } }

async function send(method, route, body) {
    const options = { method, headers: {} };
    if (body !== undefined) {
        options.headers["Content-Type"] = "application/json";
        options.body = JSON.stringify(body);
    }
    const answer = await fetch(BASE + route, options);
    if (!answer.ok) { throw new Error("status " + answer.status); }
    return answer.json();
}
const person = async id => new Person(await send("GET", "/users/" + id));
const posts = async user => (await send("GET", "/posts?userId=" + user)).map(v => new Post(v));
const add = async entry => new Post(await send("POST", "/posts", { userId: entry.user, id: entry.id, title: entry.title, body: entry.body }));

async function timed(name, rounds, work) {
    const times = [];
    let check = 0;
    for (let i = 0; i < rounds; i++) {
        const started = process.hrtime.bigint();
        check += await work();
        times.push(Number(process.hrtime.bigint() - started));
    }
    times.sort((a, b) => a - b);
    console.log(name + " " + Math.floor(times[Math.floor(rounds / 2)] / 1000000) + " " + check);
}

async function main() {
    const rounds = Number(process.argv[2]);
    const entry = new Post({ userId: 1, id: 0, title: "a title", body: "some words" });
    await person(1);
    await timed("person", rounds, async () => (await person(1)).name.length);
    await timed("posts", rounds, async () => (await posts(1)).length);
    await timed("add", rounds, async () => (await add(entry)).title.length);
}

main();
