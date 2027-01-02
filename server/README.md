# The leaderboard's server

`worker.js` is a Cloudflare Worker (free plan) with a D1 database, at <https://x3-scores.stdenys.workers.dev>. The app's side of it is `src/board.h`. Both are made over from Retro Console Pinball Lounge.

**What is kept:** a name (chosen by the player, 10 characters), the score, the level, when it came, and whether from Android or a handheld. No address, no account, nothing about the phone. Android and the R36S (with the handhelds like it) have boards of their own. On each, the best score of a name today, this week, this month and of all time, and the best hundred of each. The day is London's; the week starts on Monday; a score counts when it arrives.

**What it does not do:** prove that a score was played. The app's code is public, so its check (`k`) only stops slips and idle changes. False scores are taken out by hand.

## Taking out a score, blocking a word

In Cloudflare: Storage & databases, D1, `x3-scores`, Console:

```sql
SELECT * FROM scores ORDER BY device, span, score DESC;
DELETE FROM scores WHERE name = 'SOMEONE';
INSERT INTO blocked VALUES ('WORD');      -- capitals, letters only: refused inside any name
```

## Changing it

`node server/try.mjs` checks it on your own computer, and `node server/try.mjs 8123` runs it there. Then, in this folder, `npx wrangler deploy`. Nothing deploys it by itself.

A fork needs its own: `npx wrangler d1 create NAME`, its id in `wrangler.jsonc`, `npx wrangler d1 execute NAME --remote --file=schema.sql`, `npx wrangler deploy`, and the new address in `BOARD_SITE` (`src/board.h`).

It takes 250 scores an hour, all together, so that the free plan's writes of the day are not used up.
