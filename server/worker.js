/*
 * worker.js - the leaderboard of Tempest X: scores sent by Tx3, and a page to look at them. A Cloudflare Worker with a D1 database (README.md).
 * It is the leaderboard of Retro Console Pinball Lounge, made over for one game.
 *
 *   GET  /?t=SPAN             the page: the ten best of today, this week, this month or all time, on Android and on the R36S
 *   GET  /?t=SPAN&d=DEVICE    the best hundred of one of them
 *   GET  /boards?n=NAME       the four Android boards as text, for the app
 *   GET  /add?n=&s=&l=&k=     what the QR code of a handheld opens: the score, and a button to send it (a link alone sends nothing)
 *   POST /score  n s l k      a score and the level reached. Answers with the name's place in each board; from the page, goes back to it
 *
 * The two devices have boards of their own. Android sends by itself, and a handheld only ever by the page of its QR code: that tells them apart.
 *
 * The text of a board: "#SPAN RANK HOWMANY BEST" (RANK 0: not among the first hundred), then a line each: name, tab, score, tab, level.
 * The answer to a score: "RANK HOWMANY BEST" of all time, then "today RANK week RANK month RANK".
 *
 * Nothing is kept of who sends: no address, no account. `k` only keeps a score from being changed by a slip or for fun; it is no secret (the app's code
 * is public), so a false score can be sent by who wants to, and is taken out by hand.
 */
const MOST = 99999999;     /* the game's score has eight digits, */
const LEVELS = 99;         /* and its levels two */
const KEPT = 100;          /* of each span */
const HOURLY = 250;        /* scores taken in an hour, all together: well under the day's free writes, which other sites of the account need too */
const SPANS = { today: "Today", week: "Week", month: "Month", all: "All time" };

const DEVICES = { android: "Android", r36s: "R36S" };      /* r36s: and the handhelds like it */

const esc = (s) => String(s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
const say = (s, status = 200) => new Response(s, { status, headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });

/* A name as the boards have it: capitals, digits, a few signs, 10 at most; "" if nothing is left */
export const clean = (n) => String(n ?? "").toUpperCase().replace(/[^A-Z0-9 .!-]/g, "").replace(/ +/g, " ").trim().slice(0, 10).trim();

/* the check of a score: FNV-1a, as score_check in the app (src/board.h) */
export function check(n, s, l) {
  let h = 0x811c9dc5;
  for (const c of new TextEncoder().encode(`${n}|${s}|${l}|x3-wrapper`)) h = Math.imul(h ^ c, 0x01000193) >>> 0;
  return h.toString(16).padStart(8, "0");
}

/* the spans of a moment, as the database names them: the day is London's, the week starts on Monday */
export function spans(ms) {
  const day = new Intl.DateTimeFormat("en-CA", { timeZone: "Europe/London", year: "numeric", month: "2-digit", day: "2-digit" }).format(ms);
  const d = new Date(`${day}T00:00:00Z`);
  d.setUTCDate(d.getUTCDate() - (d.getUTCDay() + 6) % 7);
  return { today: `d${day}`, week: `w${d.toISOString().slice(0, 10)}`, month: `m${day.slice(0, 7)}`, all: "all" };
}

/* What was sent, looked at: { n, s, l } or a string that says what is wrong. m: the name the check was made with, if the player has changed it on the page */
function read(p, named = true) {
  const n = clean(p.get("n")), s = p.get("s") ?? "", l = p.get("l") ?? "";
  if (!/^[1-9][0-9]{0,7}$/.test(s) || Number(s) > MOST || !/^[1-9][0-9]?$/.test(l) || Number(l) > LEVELS) return "No such score";
  if (p.get("k") !== check(clean(p.get("m") ?? p.get("n")), s, l)) return "The score did not arrive whole";
  if (named && !n) return "A name is needed";
  return { n, s: Number(s), l: Number(l) };
}

/* a word that is not wanted, also written with digits */
async function rude(db, n) {
  const plain = n.replace(/[013457!]/g, (c) => ({ 0: "O", 1: "I", 3: "E", 4: "A", 5: "S", 7: "T", "!": "I" })[c]).replace(/[^A-Z]/g, "");
  return !!(await db.prepare("SELECT 1 FROM blocked WHERE instr(?1, word) > 0 OR instr(?2, word) > 0 LIMIT 1").bind(plain, n.replace(/[^A-Z]/g, "")).first());
}

/* the four boards of a device, the first hundred of each: { today: [...], ... } */
async function boards(db, d) {
  const at = spans(Date.now()), names = Object.keys(SPANS);
  const all = await db.batch(names.map((t) => db.prepare("SELECT name, score, level FROM scores WHERE device = ?1 AND span = ?2 ORDER BY score DESC, at LIMIT ?3").bind(d, at[t], KEPT)));
  return Object.fromEntries(names.map((t, i) => [t, all[i].results]));
}
const place = (rows, n) => (n ? rows.findIndex((r) => r.name === n) + 1 : 0);
const line = (rows, n) => { const i = place(rows, n); return `${i} ${rows.length} ${i ? rows[i - 1].score : 0}`; };

/* A score kept, in each span if it is the name's best there and among the first hundred */
async function keep(db, d, { n, s, l }) {
  const ms = Date.now(), now = Math.floor(ms / 1000), hour = Math.floor(now / 3600), at = Object.values(spans(ms));
  const h = await db.prepare("INSERT INTO hours (hour, n) VALUES (?1, 1) ON CONFLICT (hour) DO UPDATE SET n = n + 1 RETURNING n").bind(hour).first();
  if (h.n > HOURLY) return "!Too many scores just now: try later";
  if (await rude(db, n)) return "Please choose another name";
  await db.batch(at.flatMap((span) => [
    db.prepare("INSERT INTO scores (device, span, name, score, level, at) VALUES (?1, ?2, ?3, ?4, ?5, ?6) " +
      "ON CONFLICT (device, span, name) DO UPDATE SET score = excluded.score, level = excluded.level, at = excluded.at WHERE excluded.score > scores.score").bind(d, span, n, s, l, now),
    db.prepare("DELETE FROM scores WHERE device = ?1 AND span = ?2 AND score < (SELECT score FROM scores WHERE device = ?1 AND span = ?2 ORDER BY score DESC, at LIMIT 1 OFFSET ?3)").bind(d, span, KEPT - 1),
  ]));
  if (h.n === 1) await db.batch([
    db.prepare("DELETE FROM hours WHERE hour < ?1").bind(hour),
    db.prepare("DELETE FROM scores WHERE span NOT IN (?1, ?2, ?3, ?4)").bind(...at),
  ]);
  return "";
}

const PAGE = (title, body, status = 200, two = false) => new Response(`<!DOCTYPE html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1"><meta name="robots" content="noindex"><title>${title}</title><style>
:root{color-scheme:dark}*{box-sizing:border-box}
body{margin:0;background:#03030f;color:#e6f2ff;font:16px/1.45 ui-monospace,Menlo,Consolas,monospace;padding:28px 16px 48px}
main{max-width:560px;margin:0 auto}main.two{max-width:1060px}.two nav{max-width:560px}.two .b{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,340px),1fr));gap:30px 40px}h2{font-size:1.1rem;font-weight:700;margin:0 0 10px;color:#ff5cf0;letter-spacing:.06em}h2 a{float:right;font-size:.85rem;font-weight:400;letter-spacing:0}h1{color:#4dff99;font-size:1.5rem;letter-spacing:.06em;margin:0 0 4px;text-shadow:0 0 14px #0f8}p{color:#93a3c4;margin:0 0 22px}a{color:#4dff99}
nav{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;margin:0 0 18px}nav a{padding:10px 2px;border:1px solid #2b3a78;border-radius:8px;text-decoration:none;color:#c3d2f5;text-align:center;font-size:.85rem}
nav a[aria-current]{background:#4dff99;border-color:#4dff99;color:#00190c;font-weight:700}
table{width:100%;border-collapse:collapse}th{color:#93a3c4;font-weight:400;font-size:.8rem;text-align:left;padding:0 6px 6px}td{padding:7px 6px;white-space:nowrap;border-top:1px solid #151c40}
td:first-child{color:#93a3c4;width:2.6em}th:nth-child(n+3),td:nth-child(n+3){text-align:right;font-variant-numeric:tabular-nums}td:nth-child(3){color:#ffd34d}
tr:nth-child(1) td:nth-child(2){color:#ff5cf0;text-shadow:0 0 12px #f0f}
.none{color:#93a3c4;margin:0}form{border:1px solid #2b3a78;border-radius:10px;padding:18px}
.big{font-size:2rem;color:#ffd34d;margin:0}.lv{color:#93a3c4;margin:0 0 16px}label{display:block;color:#93a3c4;margin-bottom:6px}
input{width:100%;font:inherit;font-size:1.2rem;padding:10px;background:#03030f;color:#fff;border:1px solid #4a5aa5;border-radius:8px;text-transform:uppercase}
button{margin-top:14px;width:100%;font:inherit;font-weight:700;padding:13px;border:0;border-radius:8px;background:#4dff99;color:#00190c;cursor:pointer}
footer{margin-top:28px;font-size:.85rem}
</style></head><body><main${two ? ' class="two"' : ""}>${body}<footer><a href="https://github.com/Znidz/X3-Wrapper">Get Tx3</a></footer></main></body></html>`, { status, headers: { "content-type": "text/html; charset=utf-8", "cache-control": "no-store",
  "content-security-policy": "default-src 'none'; style-src 'unsafe-inline'; form-action 'self'; base-uri 'none'; frame-ancestors 'none'", "referrer-policy": "no-referrer" } });
const wrong = (text) => PAGE("Tx3 scores", `<h1>Tx3</h1><p>${esc(text)}.</p><p><a href="/">The leaderboard</a></p>`, 400);

/* The boards of a span; none asked for: the shortest that has a score. Of one device, whole, or the ten best of each */
async function home(db, asked, device) {
  const one = Object.hasOwn(DEVICES, device ?? "") ? device : "", shown = one ? [one] : Object.keys(DEVICES);
  const b = Object.fromEntries(await Promise.all(shown.map(async (d) => [d, await boards(db, d)])));
  const t = Object.hasOwn(SPANS, asked ?? "") ? asked : Object.keys(SPANS).find((k) => shown.some((d) => b[d][k].length)) ?? "all";
  const table = (rows) => rows.length ? `<table><thead><tr><th></th><th>Name</th><th>Score</th><th>Level</th></tr></thead><tbody>` + rows.map((r, i) =>
    `<tr><td>${i + 1}</td><td>${esc(r.name)}</td><td>${r.score.toLocaleString("en-GB")}</td><td>${r.level}</td></tr>`).join("") + `</tbody></table>` : `<p class="none">No scores yet.</p>`;
  return PAGE("Tx3: the leaderboard", `<h1>TEMPEST X: TOP SCORES</h1><p>Sent by players of Tx3. Set a nickname in its menu to be here.</p><nav>` +
    Object.entries(SPANS).map(([k, v]) => `<a href="/?t=${k}${one && `&amp;d=${one}`}"${k === t ? ' aria-current="page"' : ""}>${v}</a>`).join("") + `</nav><div class="b">` +
    shown.map((d) => `<section><h2>${DEVICES[d]}${one ? `<a href="/?t=${t}">Both boards</a>` : b[d][t].length > 10 ? `<a href="/?t=${t}&amp;d=${d}">All ${b[d][t].length}</a>` : ""}</h2>${table(one ? b[d][t] : b[d][t].slice(0, 10))}</section>`).join("") + `</div>`, 200, !one);
}

/* The page of a handheld's QR code */
function add(p) {
  const v = read(p, false);
  if (typeof v === "string") return wrong(v);
  return PAGE("Send your score", `<h1>TEMPEST X</h1><p>Send this score to the R36S leaderboard?</p>
<form method="post" action="/score"><p class="big">${v.s.toLocaleString("en-GB")}</p><p class="lv">Level ${v.l}</p><label for="n">Name, up to 10 characters. Everyone can see it.</label>
<input id="n" name="n" maxlength="10" required autocomplete="off" value="${esc(v.n)}"><input type="hidden" name="m" value="${esc(v.n)}">
<input type="hidden" name="s" value="${v.s}"><input type="hidden" name="l" value="${v.l}"><input type="hidden" name="k" value="${esc(p.get("k"))}"><input type="hidden" name="page" value="1"><button>SEND</button></form>`);
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url), db = env.DB;
    try {
      if (request.method === "POST" && url.pathname === "/score") {
        if (Number(request.headers.get("content-length") ?? 0) > 1000) return say("Too long", 413);
        const p = new URLSearchParams((await request.text()).slice(0, 1000)), page = p.get("page") === "1", d = page ? "r36s" : "android";
        const v = read(p), bad = typeof v === "string" ? v : await keep(db, d, v);
        if (bad) return page ? wrong(bad.replace("!", "")) : say(bad.replace("!", ""), bad[0] === "!" ? 429 : 400);      /* 429: the app tries again later */
        if (page) return new Response(null, { status: 303, headers: { location: "/?t=today&d=r36s" } });
        const b = await boards(db, d);
        return say(`${line(b.all, v.n)}\n` + ["today", "week", "month"].map((t) => `${t} ${place(b[t], v.n)}`).join(" ") + "\n");
      }
      if (request.method !== "GET") return say("No", 405);
      if (url.pathname === "/") return await home(db, url.searchParams.get("t"), url.searchParams.get("d"));
      if (url.pathname === "/add") return add(url.searchParams);
      if (url.pathname === "/boards") {
        const n = clean(url.searchParams.get("n")), b = await boards(db, "android");
        return say(Object.keys(SPANS).map((t) => `#${t} ${line(b[t], n)}\n` + b[t].slice(0, 10).map((r) => `${r.name}\t${r.score}\t${r.level}\n`).join("")).join(""));
      }
      return say("Nothing here", 404);
    } catch (e) {
      console.error(e);
      return say("The leaderboard is not answering", 503);
    }
  },
};
