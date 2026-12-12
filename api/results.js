"use strict";
// Итоги жизни с игровых серверов и лидерборд (Roadmap, этап 2, п. 8; владелец, 2026-11-27).
//
// POST /node/results (Authorization: Bearer NODE_SECRET, как heartbeat) { results: [{ run, account, mode, score, kills, days,
// death }] } — до 100 за раз (сервер шлёт по 40). Каждый итог — одной транзакцией:
//   - runs: run — от игрового сервера, свой у каждой жизни; такой уже был — ничего (повтор доставки не начисляет второй раз);
//   - stats (сезон CURRENT_SEASON × режим): убийства, смерти (death 1; 0 — сервер остановился, жизнь прервана), дни, очки —
//     суммой; лучшие за забег — максимумом;
//   - хлеб: ⌊очки / 2500⌋ (без пределов оригинала: 500 за игру, 1 в минуту жизни — владелец, todo.md) + за каждый новый уровень
//     10 × уровень (уровень — accounts.level_of, по очкам сезона до и после).
// Ответ: { ok, dup, bad } — сколько начислено, повторов, отброшено (не тот вид, нет аккаунта).
//
// GET /leaderboard?range=all|week|today&mode=total|normal|forest|zombie|vampire&sort=score|kill|time&season=N — окно
// лидерборда клиента (views/leaderboard.js): прошлые сезоны — доски оригинала, текущий — свои (ниже, «Лидерборд»)
const { db, transaction } = require("./db");
const config = require("./config");
const accounts = require("./accounts");

const BREAD_PER_SCORE = 2500;
const DAY = 24 * 3600 * 1000;
const RUN_RE = /^[A-Za-z0-9._-]{8,80}$/;
const MAX_BATCH = 100;

const q = {
	run_add:   db.prepare("INSERT OR IGNORE INTO runs (run, account, season, mode, score, kills, days, death, created) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)"),
	run_bread: db.prepare("UPDATE runs SET bread = ? WHERE run = ?"),
	stats_add: db.prepare(`INSERT INTO stats (account, season, mode, kill, death, time, score_total, best_kill, best_time, best_score)
		VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
		ON CONFLICT (account, season, mode) DO UPDATE SET
			kill = kill + excluded.kill, death = death + excluded.death, time = time + excluded.time,
			score_total = score_total + excluded.score_total, best_kill = MAX(best_kill, excluded.best_kill),
			best_time = MAX(best_time, excluded.best_time), best_score = MAX(best_score, excluded.best_score)`),
	bread_add: db.prepare("UPDATE accounts SET bread = bread + ? WHERE id = ?"),
};

const count = (v, max) => Number.isSafeInteger(v) && v >= 0 && v <= max;

// Один итог: "ok" | "dup" | "bad"
function apply(r) {
	if (!r || typeof r !== "object" || typeof r.run !== "string" || !RUN_RE.test(r.run)) return "bad";
	if (!count(r.account, 0xFFFFFFFF) || !count(r.mode, 31) || !count(r.score, 0xFFFFFFFF) || !count(r.kills, 1e6) ||
		!count(r.days, 1e6) || (r.death !== 0 && r.death !== 1)) return "bad";
	const acc = accounts.get(r.account);
	if (!acc) return "bad";
	return transaction(() => {
		const season = config.CURRENT_SEASON;
		if (q.run_add.run(r.run, acc.id, season, r.mode, r.score, r.kills, r.days, r.death, Date.now()).changes !== 1) return "dup";
		const before = accounts.level_of(acc);
		q.stats_add.run(acc.id, season, r.mode, r.kills, r.death, r.days, r.score, r.kills, r.days, r.score);
		const after = accounts.level_of(acc);
		let bread = Math.floor(r.score / BREAD_PER_SCORE);
		for (let level = before + 1; level <= after; level++) bread += 10 * level;
		if (bread > 0) {
			q.bread_add.run(bread, acc.id);
			q.run_bread.run(bread, r.run);
		}
		return "ok";
	});
}

function submit(body) {
	const list = body && Array.isArray(body.results) ? body.results : null;
	if (!list || list.length > MAX_BATCH) return { error: "format" };
	const out = { ok: 0, dup: 0, bad: 0 };
	for (const r of list) out[apply(r)]++;
	if (out.bad) console.log("[results] отброшено итогов:", out.bad, "из", list.length);
	return out;
}

// --- Лидерборд (владелец, 2026-11-27) ---
// Прошлые сезоны (season < ARCHIVE_SEASONS: 0…7, «сезоны 1–8») — доски оригинала как есть (original_boards/, скачаны
// tools/fetch_original_boards.js: 5 досок × 3 сортировки × 8 сезонов, до 1000 строк). Текущий и дальше — свои:
//   total (ALL MODES) — очки сезона по аккаунтам: наши игры (stats) + очки этого сезона из переноса аккаунта (import_seasons:
//     перенёс — попал в total); дни и убийства — только наши игры;
//   режим (normal, forest, zombie, vampire) — лучший забег каждого (runs) за сезон / 7 дней / 24 часа; за весь сезон — вместе с
//     рекордами оригинала за этот сезон, если их снимок есть (8-<режим>-<сортировка>.json; ALL MODES — без них). Sea farm на досках
//     режимов нет — только в total (владелец: как у оригинала, рекорд в sea farm не попадает никуда, кроме очков аккаунта).
// Строка — как у оригинала: [0, имя, режим (total — 10), очки, дни, убийства, очки сезона (уровень), id]; до 1000
const ARCHIVE_SEASONS = 8;
const ARCHIVE_DIR = require("path").join(__dirname, "original_boards");
const BOARD_MODES = { normal: 0, zombie: 2, vampire: 3, forest: 4 };   // номера WORLD.MODE_*; зомби у нас нет — пусто
const TOTAL_MODE = 10;                                                  // как у оригинала в строках ALL MODES
const SORT_COL = { score: "score", kill: "kills", time: "days" };
const RANGE_MS = { all: 0, week: 7 * DAY, today: DAY };
const BOARD_SIZE = 1000, CACHE_MS = 10000;
const cache = new Map();   // ключ → { at, json }; архив — без срока
const SEASON_SCORE = `SELECT account, SUM(score) AS score, SUM(days) AS days, SUM(kills) AS kills FROM (
		SELECT account, score_total AS score, time AS days, kill AS kills FROM stats WHERE season = ?
		UNION ALL SELECT account, score, 0, 0 FROM import_seasons WHERE season = ?) GROUP BY account`;
const total_q = {}, runs_q = {};
for (const [sort, col] of Object.entries(SORT_COL)) {
	total_q[sort] = db.prepare(`SELECT t.account, a.name, t.score, t.days, t.kills FROM (${SEASON_SCORE}) t
		JOIN accounts a ON a.id = t.account ORDER BY t.${col} DESC, t.account ASC LIMIT ${BOARD_SIZE}`);
	runs_q[sort] = db.prepare(`SELECT b.account, a.name, b.score, b.days, b.kills, COALESCE(s.score, 0) AS season_score FROM (
		SELECT account, score, days, kills, created, ROW_NUMBER() OVER (PARTITION BY account ORDER BY ${col} DESC, created ASC) AS rn
		FROM runs WHERE season = ? AND mode = ? AND created >= ?) b
		JOIN accounts a ON a.id = b.account LEFT JOIN (${SEASON_SCORE}) s ON s.account = b.account
		WHERE b.rn = 1 ORDER BY b.${col} DESC, b.created ASC LIMIT ${BOARD_SIZE}`);
}

const SORT_INDEX = { score: 3, kill: 5, time: 4 };   // столбец строки доски для сортировки
const original_cache = new Map();                    // доски оригинала для слияния — разобранные, без срока
function archive_rows(key) {
	if (!original_cache.has(key)) {
		let rows = [];
		try { rows = JSON.parse(require("fs").readFileSync(require("path").join(ARCHIVE_DIR, key + ".json"), "utf8")); } catch (e) {}
		original_cache.set(key, Array.isArray(rows) ? rows : []);
	}
	return original_cache.get(key);
}

// JSON-текст доски (строки или "[]")
function leaderboard(query) {
	const season = Number(query.season), sort = String(query.sort), mode = String(query.mode), range = String(query.range);
	if (!Number.isInteger(season) || season < 0 || season > config.CURRENT_SEASON || !(sort in SORT_COL) || !(range in RANGE_MS)) return "[]";
	if (mode !== "total" && !(mode in BOARD_MODES)) return "[]";
	if (season < ARCHIVE_SEASONS) {   // прошлый сезон: доска оригинала (у прошлых сезонов клиент спрашивает только range=all)
		const key = season + "-" + mode + "-" + sort;
		const hit = cache.get(key);
		if (hit) return hit.json;
		let json = "[]";
		try { json = require("fs").readFileSync(require("path").join(ARCHIVE_DIR, key + ".json"), "utf8"); } catch (e) {}
		cache.set(key, { at: Infinity, json });
		return json;
	}
	const key = [season, mode, range, sort].join("/");
	const hit = cache.get(key);
	if (hit && hit.at > Date.now() - CACHE_MS) return hit.json;
	const name = l => l.name || "Starver#" + l.account;
	let rows;
	if (mode === "total") {
		rows = total_q[sort].all(season, season).map(l => [0, name(l), TOTAL_MODE, l.score, l.days, l.kills, l.score, l.account]);
	} else {
		// Неделя и день — только у текущего сезона (так и клиент: у прошлых — весь сезон)
		const since = range === "all" || season !== config.CURRENT_SEASON ? 0 : Date.now() - RANGE_MS[range];
		rows = runs_q[sort].all(season, BOARD_MODES[mode], since, season, season)
			.map(l => [0, name(l), BOARD_MODES[mode], l.score, l.days, l.kills, l.season_score, l.account]);
		// Рекорды оригинала за этот сезон (владелец, 2026-11-27): снимок досок режимов его текущего сезона
		// (original_boards/8-<режим>-<сортировка>.json, tools/fetch_original_boards.js 8) — на доске за весь сезон вместе с
		// нашими забегами, общим порядком, лучшие BOARD_SIZE. Неделя и день — только наши. С аккаунтами не связаны: «YOU» у них нет
		if (since === 0) {
			const original_rows = archive_rows(season + "-" + mode + "-" + sort);
			if (original_rows.length) {
				const col = SORT_INDEX[sort];
				rows = rows.concat(original_rows).sort((a, b) => b[col] - a[col]).slice(0, BOARD_SIZE);   // sort стабильный: равные — наши выше
			}
		}
	}
	const json = JSON.stringify(rows);
	for (const [k, v] of cache) if (v.at !== Infinity && v.at <= Date.now() - CACHE_MS) cache.delete(k);
	cache.set(key, { at: Date.now(), json });
	return json;
}

module.exports = { submit, leaderboard, BREAD_PER_SCORE };
