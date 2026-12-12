"use strict";
// Аккаунты: вход (Google, e-mail + пароль, ключ starve_account импортированного аккаунта; Facebook убран — владелец,
// 2026-11-27), ключи входа,
// профиль в формате оригинала, импорт
const crypto = require("crypto");
const config = require("./config");
const { db, transaction } = require("./db");
const original = require("./original");
const proxy = require("./proxy");
const credentials = require("./credentials");

const DAY = 86400000;
const MODES = 10;                                   // у оригинала в каждом массиве сезона 10 режимов
const KEY_RE = /^[A-Za-z0-9_\-]{43}$/;              // наш ключ входа: 32 случайных байта в base64url
const hash = key => crypto.createHash("sha256").update(key).digest("hex");

const q = {
	find:           db.prepare("SELECT a.* FROM logins l JOIN accounts a ON a.id = l.account WHERE l.provider = ? AND l.provider_id = ?"),
	get:            db.prepare("SELECT * FROM accounts WHERE id = ?"),
	// По почте — через email_key (credentials.email_key: у Gmail точки и +метка не считаются); на ключ один аккаунт, если вдруг
	// несколько (старые базы, db.js пишет их в лог) — меньший id
	by_email:       db.prepare("SELECT * FROM accounts WHERE email_key = ? ORDER BY id LIMIT 1"),
	// Аккаунт, куда перенесён аккаунт starve.io этого же Google (t = 0, i = номер Google), если у него ещё нет входа Google
	by_import:      db.prepare(`SELECT a.* FROM imports i JOIN accounts a ON a.id = i.account
		WHERE i.orig_type = 0 AND i.orig_userid = ? AND NOT EXISTS (SELECT 1 FROM logins l WHERE l.account = a.id AND l.provider = 0)`),
	create:         db.prepare("INSERT INTO accounts (created, last_login) VALUES (?, ?)"),
	create_email:   db.prepare("INSERT INTO accounts (email, email_key, email_verified, password_hash, created, last_login) VALUES (?, ?, 1, ?, ?, ?)"),
	login_add:      db.prepare("INSERT OR IGNORE INTO logins (provider, provider_id, account, created) VALUES (?, ?, ?, ?)"),
	google_of:      db.prepare("SELECT provider_id FROM logins WHERE account = ? AND provider = 0"),
	logins:         db.prepare("SELECT provider FROM logins WHERE account = ?"),
	email_set:      db.prepare("UPDATE accounts SET email = ?, email_key = ?, email_verified = 1 WHERE id = ?"),
	password_set:   db.prepare("UPDATE accounts SET password_hash = ? WHERE id = ?"),
	touch:          db.prepare("UPDATE accounts SET last_login = ? WHERE id = ?"),
	session_add:    db.prepare("INSERT INTO sessions (key_hash, account, created, used) VALUES (?, ?, ?, ?)"),
	session_get:    db.prepare("SELECT account, used FROM sessions WHERE key_hash = ?"),
	session_use:    db.prepare("UPDATE sessions SET used = ? WHERE key_hash = ?"),
	session_del:    db.prepare("DELETE FROM sessions WHERE key_hash = ? AND account = ?"),
	session_others: db.prepare("DELETE FROM sessions WHERE account = ? AND key_hash != ?"),
	session_all:    db.prepare("DELETE FROM sessions WHERE account = ?"),
	session_old:    db.prepare("DELETE FROM sessions WHERE used < ?"),
	import_get:     db.prepare("SELECT data FROM imports WHERE account = ?"),
	import_by_orig: db.prepare("SELECT account FROM imports WHERE orig_type = ? AND orig_userid = ?"),
	import_add:     db.prepare("INSERT INTO imports (account, orig_type, orig_userid, data, created) VALUES (?, ?, ?, ?, ?)"),
	bread_add:      db.prepare("UPDATE accounts SET bread = bread + ? WHERE id = ?"),
	kit_at_least:   db.prepare("UPDATE accounts SET kit_until = MAX(kit_until, ?) WHERE id = ?"),
	import_season:  db.prepare("INSERT OR REPLACE INTO import_seasons (account, season, score) VALUES (?, ?, ?)"),
	name_import:    db.prepare("UPDATE accounts SET name = ?, first_name = ? WHERE id = ? AND name IS NULL AND first_name = 0"),
	cosmetics:      db.prepare("SELECT kind, cid FROM cosmetics WHERE account = ?"),
	stats:          db.prepare("SELECT * FROM stats WHERE account = ?"),
};

// Старые ключи входа — раз в 6 ч
setInterval(() => q.session_old.run(Date.now() - config.SESSION_DAYS * DAY), 6 * 3600 * 1000).unref();

function get(id) {
	return Number.isSafeInteger(id) && id > 0 ? q.get.get(id) || null : null;
}

function by_email(email) {
	return email ? q.by_email.get(credentials.email_key(email)) || null : null;
}

// Новый ключ входа аккаунту (внутри транзакции или сам по себе)
function new_session(account, now) {
	const key = crypto.randomBytes(32).toString("base64url");
	q.session_add.run(hash(key), account, now, now);
	q.touch.run(now, account);
	return key;
}

// Вход проверенным id Google (provider 0; 1 — Facebook, больше не принимается): аккаунт и новый ключ входа. email — только подтверждённый Google (verify.google).
// Новый вход Google (владелец, 2026-11-29: «если почта та же — аккаунт тот же», вход Google и по почте — в один аккаунт):
//   1. аккаунт, куда перенесён аккаунт starve.io этого же Google — тот же человек (оригинал принял его ключ, а номер Google
//      у оригинала и у нас один), даже если почта у Google уже другая (Gmail можно переименовать — старый адрес продолжает
//      принимать письма: игрок зарегистрировался по старому, а Google отдаёт новый);
//   2. аккаунт, у которого эта почта подтверждена (email_key: у Gmail точки и +метка не считаются);
//   3. иначе — новый.
// Почта Google — аккаунту, у которого её ещё нет (с неё потом вход по паролю и сброс)
function login(provider, provider_id, email) {
	const now = Date.now();
	return transaction(() => {
		let acc = q.find.get(provider, provider_id);
		if (!acc && provider === 0) {
			acc = q.by_import.get(String(provider_id)) || null;
			if (acc) console.log("[login] google → account", acc.id, "(starve.io account of this Google imported there)");
		}
		if (!acc && email) {
			const owner = by_email(email);
			if (owner && owner.email_verified) acc = owner;
		}
		if (!acc) acc = q.get.get(Number(q.create.run(now, now).lastInsertRowid));
		q.login_add.run(provider, provider_id, acc.id, now);
		if (email && !acc.email && !by_email(email)) q.email_set.run(email, credentials.email_key(email), acc.id);
		const key = new_session(acc.id, now);
		return { acc: q.get.get(acc.id), key };
	});
}

// Вход по e-mail и паролю: { acc, key } или null (нет такой почты, нет пароля, пароль не тот — одинаково)
async function login_password(email, password) {
	const acc = by_email(email);
	const ok = await credentials.verify_password(password, acc && acc.email_verified ? acc.password_hash : null);
	if (!ok) return null;
	return { acc, key: new_session(acc.id, Date.now()) };
}

// Регистрация по почте (код уже проверен): { acc, key } или { error: "exists" }
function register(email, password_hash) {
	const now = Date.now();
	try {
		return transaction(() => {
			if (by_email(email)) return { error: "exists" };   // та же почта (и вариант Gmail) — уже аккаунт
			const id = Number(q.create_email.run(email, credentials.email_key(email), password_hash, now, now).lastInsertRowid);
			return { acc: q.get.get(id), key: new_session(id, now) };
		});
	} catch (e) {
		if (/UNIQUE/.test(String(e && e.message))) return { error: "exists" };
		throw e;
	}
}

// Почта аккаунту (код уже проверен): true или false — занята другим аккаунтом (и вариантом Gmail)
function set_email(account, email) {
	const other = by_email(email);
	if (other && other.id !== account) return false;
	try {
		q.email_set.run(email, credentials.email_key(email), account);
		return true;
	} catch (e) {
		if (/UNIQUE/.test(String(e && e.message))) return false;
		throw e;
	}
}

// Пароль аккаунту. keep_key: undefined — ключи входа не трогать (первый пароль из профиля); строка — оставить только этот
// (смена пароля в профиле: остальные устройства выходят); null — выходят все (сброс по коду с почты: кто бы ни был
// залогинен, его ключ больше не действует), и выдаётся новый ключ — его и возвращает
function set_password(account, password_hash, keep_key) {
	return transaction(() => {
		q.password_set.run(password_hash, account);
		if (keep_key === undefined) return null;
		if (keep_key !== null) { q.session_others.run(account, hash(String(keep_key))); return null; }
		q.session_all.run(account);
		return new_session(account, Date.now());
	});
}

// Вход ключом starve_account (владелец, 2026-11-26: запасной путь в аккаунт, если вход Google отключён, а пароля нет):
// аккаунт оригинала уже импортирован в наш — оригинал принял ключ (restore) — значит, это его хозяин. { acc, key } или
// { error }: format, facebook (аккаунт оригинала не Google), none (этот аккаунт оригинала к нам не импортирован), proxy, rate,
// key / original / crowded / data (оригинал)
async function login_original(input) {
	const key = original.parse_key(input);
	if (!key) return { error: "format" };
	if (key.t !== 0) return { error: "facebook" };
	const row = q.import_by_orig.get(key.t, key.i);
	if (!row) return { error: "none" };
	if (!proxy.can_fetch()) return { error: "proxy" };
	if (!original_call_allowed()) return { error: "rate" };
	const r = await original.fetch_profile(key);
	if (r.error) return r;
	const acc = get(row.account);
	if (!acc) return { error: "none" };
	console.log("[login] original", key.t, key.i, "→ account", acc.id);
	return { acc, key: new_session(acc.id, Date.now()) };
}

// Ключ входа клиента (userid + key) → аккаунт или null
function check_session(userid, key) {
	const id = Number(userid);
	if (!Number.isSafeInteger(id) || id <= 0 || typeof key !== "string" || !KEY_RE.test(key)) return null;
	const h = hash(key);
	const s = q.session_get.get(h);
	if (!s || s.account !== id) return null;
	const now = Date.now();
	if (s.used < now - config.SESSION_DAYS * DAY) {
		q.session_del.run(h, id);
		return null;
	}
	if (now - s.used > 60000) q.session_use.run(now, h);
	return get(id);
}

function logout(userid, key) {
	if (typeof key === "string" && KEY_RE.test(key)) q.session_del.run(hash(key), Number(userid) || 0);
}

// Прибавить массив по режимам: суммы складываются, лучшие (best*) — максимум
function add_modes(dst, src, best) {
	for (let i = 0; i < src.length; i++) {
		while (dst.length <= i) dst.push(0);
		dst[i] = best ? Math.max(dst[i], src[i]) : dst[i] + src[i];
	}
}

// Профиль, как ответ login у оригинала (клиент: ui.login_restore_data), + id аккаунта и import (0 / 1).
// Сезоны и косметика — импорт (снимок) + наше; хлеб — только счёт аккаунта (импортный уже зачислен).
// Чем владеет аккаунт: [скины, аксессуары, книги, рюкзаки, ящики] — Set id (kind = номер в original.COSMETIC_KEYS и в
// таблице cosmetics): снимок импорта + наше (спины). snap — уже прочитанный снимок, иначе читаем сами
function owned_sets(acc, snap) {
	if (snap === undefined) { const row = q.import_get.get(acc.id); snap = row ? JSON.parse(row.data) : null; }
	const owned = original.COSMETIC_KEYS.map((key) => new Set(snap ? snap.cosmetics[key] : []));
	for (const c of q.cosmetics.all(acc.id)) if (owned[c.kind]) owned[c.kind].add(c.cid);
	return owned;
}

// Набор за хлеб: сколько мс ещё действует, -1 — нет (как kit у login оригинала: клиент ставит ui.kit = now + kit)
function kit_left(acc) {
	const left = (acc.kit_until || 0) - Date.now();
	return left > 0 ? left : -1;
}

// Уровень — как у клиента (ui.js, level_formula): ⌊√(очки последнего сезона / 20 000)⌋ + 1; с ним сверяется ник в игре
// и медали уровня (server.cpp, accessory_required_level)
function level_of(acc) {
	const seasons = profile(acc).seasons;
	return Math.floor(Math.sqrt(Math.max(0, seasons[seasons.length - 1].score) / 20000)) + 1;
}

function profile(acc) {
	const row = q.import_get.get(acc.id);
	const snap = row ? JSON.parse(row.data) : null;
	const rows = q.stats.all(acc.id);

	let count = config.CURRENT_SEASON + 1;
	if (snap) count = Math.max(count, snap.seasons.length);
	for (const r of rows) count = Math.max(count, r.season + 1);

	const seasons = [];
	for (let s = 0; s < count; s++) {
		const out = { score: 0 };
		for (const key of original.SEASON_ARRAYS) out[key] = new Array(MODES).fill(0);
		const src = snap && snap.seasons[s];
		if (src) {
			out.score += src.score;
			for (const key of original.SEASON_ARRAYS) add_modes(out[key], src[key], key.indexOf("best") === 0);
		}
		seasons.push(out);
	}
	const columns = { kill: "kill", death: "death", time: "time", scoreTotal: "score_total",
		bestKill: "best_kill", bestTime: "best_time", bestScore: "best_score" };
	for (const r of rows) {
		if (r.mode < 0 || r.mode >= 32) continue;
		const out = seasons[r.season];
		out.score += r.score_total;
		for (const key of original.SEASON_ARRAYS) {
			const single = new Array(r.mode + 1).fill(0);
			single[r.mode] = r[columns[key]];
			add_modes(out[key], single, key.indexOf("best") === 0);
		}
	}

	// Косметика: у оригинала массив по id косметики, значение > 0 — есть
	const owned = owned_sets(acc, snap);
	const list = (set) => {
		const a = [];
		for (const id of set) { while (a.length <= id) a.push(0); a[id] = 1; }
		return a;
	};

	return {
		id: acc.id,
		name: acc.name || "Starver#" + acc.id,
		firstName: acc.first_name,
		bread: acc.bread,
		kit: kit_left(acc),               // набор за хлеб (shop.js, buyKit) — мс до конца, -1 — нет
		privateServerTime: 0, privateServer: "", privateServerRegion: "",
		skins: list(owned[0]), accessories: list(owned[1]), books: list(owned[2]), bags: list(owned[3]), crates: list(owned[4]),
		seasons,
		import: snap ? 1 : 0,
		// Наше, у оригинала нет: почта (подтверждённая) и пароль — окно профиля, «LOGIN & PASSWORD»; logins — чем ещё входит
		email: acc.email && acc.email_verified ? acc.email : "",
		password: acc.password_hash ? 1 : 0,
		logins: q.logins.all(acc.id).map(r => r.provider),
	};
}

// Попытки импорта на аккаунт: не больше 5 за 10 мин (каждая — запрос к оригиналу); и всего к оригиналу (импорт и вход
// ключом starve_account) — 60 в минуту
const attempts = new Map();
let original_calls = { n: 0, reset: 0 };
const importing = new Set();

function original_call_allowed() {
	const now = Date.now();
	if (original_calls.reset < now) original_calls = { n: 0, reset: now + 60000 };
	return ++original_calls.n <= 60;
}

function import_allowed(id) {
	const now = Date.now();
	const a = attempts.get(id);
	if (!a || a.reset < now) attempts.set(id, { n: 1, reset: now + 10 * 60000 });
	else if (++a.n > 5) return false;
	return original_call_allowed();
}
setInterval(() => { const now = Date.now(); for (const [id, a] of attempts) if (a.reset < now) attempts.delete(id); }, 60000).unref();

// Импорт: { ok } или { error }:
//   format — не строка starve_account; facebook — аккаунт оригинала не Google (Facebook убран, владелец, 2026-11-27);
//   done — этот аккаунт уже импортировал; owner — аккаунт оригинала Google, а вошёл не тем Google; used — этот аккаунт
//   оригинала уже перенесён в другой; busy — уже идёт; rate — много попыток; key / original / crowded / data — от оригинала
//   (original.fetch_profile)
async function do_import(acc, input) {
	const key = original.parse_key(input);
	if (!key) return { error: "format" };
	if (key.t !== 0) return { error: "facebook" };
	if (!proxy.can_fetch()) return { error: "proxy" };   // нет прокси — к оригиналу не ходим (и попытку не считаем)
	if (q.import_get.get(acc.id)) return { error: "done" };
	// Google-аккаунт оригинала: у нашего аккаунта есть вход Google — только тот же Google (номер аккаунта Google один на все
	// сайты). Входа Google нет (почта и пароль) — по одному ключу: доказательство — сам ключ (владелец, 2026-11-26: чтобы
	// импорт не ломался при LOGIN_METHODS=password). Один аккаунт оригинала — только в один наш: проверка used и, на случай
	// двух импортов разом, UNIQUE (orig_type, orig_userid) в imports — второй получает used
	const google = q.google_of.all(acc.id);
	if (google.length > 0 && !google.some(r => r.provider_id === key.i)) return { error: "owner" };
	if (q.import_by_orig.get(key.t, key.i)) return { error: "used" };
	if (importing.has(acc.id)) return { error: "busy" };
	if (!import_allowed(acc.id)) return { error: "rate" };

	importing.add(acc.id);
	try {
		const r = await original.fetch_profile(key);
		if (r.error) return r;
		const { unknown, ...snap } = r.snap;   // unknown — сколько косметики не из белого списка (в лог, не в базу)
		transaction(() => {
			q.import_add.run(acc.id, key.t, key.i, JSON.stringify(snap), Date.now());
			q.bread_add.run(snap.bread, acc.id);
			// Набор за хлеб у оригинала ещё действует — у нас до того же срока (или дольше, если наш больше)
			if (snap.kit > 0) q.kit_at_least.run(Date.now() + snap.kit, acc.id);
			// Очки сезонов — для ALL MODES нашего сезона (results.js, leaderboard)
			snap.seasons.forEach((s, season) => { if (s.score > 0) q.import_season.run(acc.id, season, s.score); });
			// Свой ник оригинала — если у нас ник ещё не меняли
			if (snap.name) q.name_import.run(snap.name, snap.firstName, acc.id);
		});
		console.log("[import] account", acc.id, "← original", key.i, "bread", snap.bread, snap.kit > 0 ? "kit " + Math.round(snap.kit / 3600000) + " h" : "", unknown ? "(косметики не из белого списка: " + unknown + ")" : "");
		return { ok: true };
	} catch (e) {
		if (/UNIQUE/.test(String(e && e.message))) return { error: q.import_get.get(acc.id) ? "done" : "used" };
		throw e;
	} finally {
		importing.delete(acc.id);
	}
}

module.exports = {
	get, by_email, login, login_password, register, set_email, set_password, login_original,
	check_session, logout, profile, do_import, owned_sets, kit_left, level_of,
};
