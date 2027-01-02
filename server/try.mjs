/* Runs the leaderboard on this computer, with a database in memory: node server/try.mjs [port]. With no port it checks itself and ends. Needs Node 22. */
import { DatabaseSync } from "node:sqlite";
import { readFileSync } from "node:fs";
import { createServer } from "node:http";
import assert from "node:assert";
import worker, { check } from "./worker.js";

/* as much of D1 as worker.js uses */
const sql = new DatabaseSync(":memory:");
sql.exec(readFileSync(new URL("schema.sql", import.meta.url), "utf8"));
const numbered = (v) => Object.fromEntries(v.map((x, i) => [`?${i + 1}`, x]));
const stmt = (q, v = []) => ({ bind: (...w) => stmt(q, w), all: async () => ({ results: sql.prepare(q).all(numbered(v)) }), first: async () => sql.prepare(q).get(numbered(v)) ?? null });
const env = { DB: { prepare: (q) => stmt(q), batch: async (l) => { const r = []; for (const s of l) r.push(await s.all()); return r; } } };
const ask = (path, body) => worker.fetch(new Request(`http://x${path}`, body ? { method: "POST", body: new URLSearchParams(body) } : {}), env);
const send = (n, s, l, more = {}) => ask("/score", { n, s, l, k: check(n, s, l), ...more });

if (process.argv[2]) {
  createServer(async (q, a) => {
    let body = ""; for await (const c of q) body += c;
    const r = await worker.fetch(new Request(`http://${q.headers.host}${q.url}`, { method: q.method, headers: { "content-type": q.headers["content-type"] ?? "" }, ...(body ? { body } : {}) }), env);
    console.log(q.method, q.url, body, r.status); a.writeHead(r.status, Object.fromEntries(r.headers)); a.end(await r.text());
  }).listen(Number(process.argv[2]), "127.0.0.1");
} else {
  let r = await send("JOE", "12345", "7"); assert.equal(r.status, 200); assert.equal(await r.text(), "1 1 12345\ntoday 1 week 1 month 1\n");
  await send("ANN", "20000", "9"); r = await send("JOE", "500", "2"); assert.match(await r.text(), /^2 2 12345\n/);             // a lower score changes nothing
  assert.match(await (await ask("/boards?n=joe")).text(), /^#today 2 2 12345\nANN\t20000\t9\nJOE\t12345\t7\n#week/);
  assert.equal((await send("JOE", "99999", "7", { k: "00000000" })).status, 400);                                            // changed on the way
  for (const [s, l] of [["0", "1"], ["100000000", "1"], ["5", "0"], ["5", "100"], ["-5", "1"], ["5x", "1"]]) assert.equal((await send("JOE", s, l)).status, 400);
  assert.equal((await send("", "5", "1")).status, 400);
  sql.exec("INSERT INTO blocked VALUES ('RUDE')"); assert.equal((await send("RUD3 1", "5", "1")).status, 400);
  r = await ask(`/add?n=JOE&s=30000&l=11&k=${check("JOE", "30000", "11")}`); assert.match(await r.text(), /30,000/);
  r = await ask("/score", { n: "Bob", m: "JOE", s: "30000", l: "11", k: check("JOE", "30000", "11"), page: "1" }); assert.equal(r.status, 303);      // another name typed on the page
  const both = await (await ask("/")).text(); assert.match(both, /Android<\/h2>.*ANN.*JOE.*R36S<\/h2>.*BOB<\/td><td>30,000<\/td><td>11/s);      // each device on its own board
  assert.doesNotMatch(await (await ask("/boards?n=bob")).text(), /BOB/); assert.doesNotMatch(await (await ask("/?d=r36s")).text(), /ANN/);
  assert.equal((await ask("/add?n=<b>&s=1&l=1&k=x")).status, 400);
  for (let i = 0; i < 120; i++) await send(`P${i}`, String(40000 + i), "3"); assert.equal(sql.prepare("SELECT count(*) c FROM scores WHERE device = 'android' AND span = 'all'").get().c, 100);      // the best hundred
  assert.match(await (await send("DRIBBLY MINOTAUR", "70000", "9")).text(), /^1 /); assert.match(await (await ask("/boards?n=dribbly+minotaur")).text(), /DRIBBLY MINOTAUR\t70000/);
  let last; for (let i = 0; i < 150; i++) last = await send("LATE", "60000", "3"); assert.equal(last.status, 429);
  console.log("the server is fine");
}
