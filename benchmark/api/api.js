// A WEB API CLIENT, measured: what api.sharp does, in JavaScript (Node): fetch, JSON.parse, and
// the answer put into classes field by field.   node api.js <base address> <rounds> <warm-up rounds>

class UserInfo {
    constructor(v) {
        this.login = v.login; this.id = v.id; this.name = v.name; this.company = v.company; this.location = v.location;
        this.bio = v.bio; this.publicRepos = v.public_repos; this.followers = v.followers; this.siteAdmin = v.site_admin;
    }
}
class Repo {
    constructor(v) {
        this.id = v.id; this.name = v.name; this.fullName = v.full_name; this.description = v.description; this.fork = v.fork;
        this.stargazersCount = v.stargazers_count; this.forksCount = v.forks_count; this.language = v.language;
    }
}
class Issue {
    constructor(v) { this.number = v.number; this.title = v.title; this.state = v.state; this.comments = v.comments; }
}

class GitHub {
    constructor(baseUrl) { this.baseUrl = baseUrl; this.headers = { Accept: "application/json" }; }

    async send(method, route, body) {
        const options = { method, headers: this.headers };
        if (body !== undefined) {
            options.headers = { ...this.headers, "Content-Type": "application/json" };
            options.body = JSON.stringify(body);
        }
        const answer = await fetch(this.baseUrl + route, options);
        if (!answer.ok) { throw new Error("status " + answer.status); }
        return answer.json();
    }
    async user(name) { return new UserInfo(await this.send("GET", "/users/" + encodeURIComponent(name))); }
    async repos(name, perPage) {
        return (await this.send("GET", "/users/" + encodeURIComponent(name) + "/repos?per_page=" + perPage)).map(v => new Repo(v));
    }
    async openIssue(owner, repo, issue) {
        return new Issue(await this.send("POST", "/repos/" + encodeURIComponent(owner) + "/" + encodeURIComponent(repo) + "/issues", issue));
    }
}

// `rounds` calls of `work`, timed in ten parts: the name, one call in the middle part (microseconds), the sum of what the calls gave
async function timed(name, rounds, work) {
    const parts = rounds < 10 ? rounds : 10;
    const each = Math.floor(rounds / parts);
    const times = [];
    let check = 0;
    for (let part = 0; part < parts; part++) {
        const started = process.hrtime.bigint();
        for (let i = 0; i < each; i++) { check += await work(); }
        times.push(Number(process.hrtime.bigint() - started) / each);
    }
    times.sort((a, b) => a - b);
    console.log(name + " " + Math.floor(times[Math.floor(parts / 2)] / 1000) + " " + check);
}

async function main() {
    const rounds = Number(process.argv[3]);
    const warm = Number(process.argv[4]);
    const client = new GitHub(process.argv[2]);
    const asked = {
        title: "Something is not right",
        body: "It happens every time the list is empty; the steps are in the attached note.",
        labels: ["bug", "list"],
    };

    for (let i = 0; i < warm; i++) {
        await client.user("octocat");
        await client.repos("octocat", 30);
        await client.openIssue("octocat", "hello", asked);
    }

    await timed("user", rounds, async () => (await client.user("octocat")).followers);
    await timed("repos", rounds, async () => {
        const found = await client.repos("octocat", 30);
        return found.length + found[29].stargazersCount;
    });
    await timed("issue", rounds, async () => (await client.openIssue("octocat", "hello", asked)).title.length);
}

main();
