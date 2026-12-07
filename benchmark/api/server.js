// The server every client of this benchmark talks to: three routes shaped like GitHub's API,
// answered from text made once. node server.js [port]   (default 8731; plain HTTP, keep-alive)
const http = require("http");

const user = JSON.stringify({
    login: "octocat", id: 583231, name: "The Octocat", company: "@github", blog: "https://github.blog",
    location: "San Francisco", email: null, hireable: false, bio: "A cat with eight arms.",
    public_repos: 8, public_gists: 8, followers: 17500, following: 9, site_admin: false,
});

const repos = [];
for (let i = 0; i < 30; i++) {
    repos.push({
        id: 1296269 + i, name: "repo-" + i, full_name: "octocat/repo-" + i, private: false,
        description: "The \"" + i + "th\" repository of the benchmark, with a description of ordinary length.",
        fork: i % 3 === 0, stargazers_count: 80 * i, watchers_count: 80 * i, forks_count: 9 * i,
        open_issues_count: i, language: i % 2 === 0 ? "Sharp" : null, default_branch: "main", size: 108 + i,
    });
}
const reposText = JSON.stringify(repos);

let issues = 0;
const server = http.createServer((request, response) => {
    const path = request.url.split("?")[0];
    if (request.method === "GET" && /^\/users\/[^/]+$/.test(path)) {
        response.writeHead(200, { "Content-Type": "application/json", "Content-Length": Buffer.byteLength(user) });
        response.end(user);
    } else if (request.method === "GET" && /^\/users\/[^/]+\/repos$/.test(path)) {
        response.writeHead(200, { "Content-Type": "application/json", "Content-Length": Buffer.byteLength(reposText) });
        response.end(reposText);
    } else if (request.method === "POST" && /^\/repos\/[^/]+\/[^/]+\/issues$/.test(path)) {
        let body = "";
        request.on("data", piece => { body += piece; });
        request.on("end", () => {
            const asked = JSON.parse(body);
            const answer = JSON.stringify({ number: ++issues, title: asked.title, state: "open", labels: asked.labels, comments: 0 });
            response.writeHead(201, { "Content-Type": "application/json", "Content-Length": Buffer.byteLength(answer) });
            response.end(answer);
        });
    } else {
        response.writeHead(404, { "Content-Type": "text/plain" });
        response.end("no such route");
    }
});
server.keepAliveTimeout = 60000;
server.listen(Number(process.argv[2] || 8731), "127.0.0.1", () => console.log("listening"));
