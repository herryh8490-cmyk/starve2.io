"use strict";
// База аккаунтов: один файл SQLite (config.DB_FILE). К ней ходит только API.
const fs = require("fs");
const path = require("path");
const { DatabaseSync } = require("node:sqlite");
const config = require("./config");
const { email_key } = require("./credentials");

if (config.DB_FILE !== ":memory:") fs.mkdirSync(path.dirname(config.DB_FILE), { recursive: true });
const db = new DatabaseSync(config.DB_FILE);

// Аккаунт живёт сам по себе (владелец, 2026-11-26): свой id, почта и пароль — по желанию; Google — только
// привязки к нему (logins). Вход можно переключить на e-mail + пароль, аккаунты, импорт и статистика не меняются
const ACCOUNTS = `(
	id             INTEGER PRIMARY KEY AUTOINCREMENT,
	email          TEXT UNIQUE,                   -- в нижнем регистре; NULL — нет
	email_key      TEXT,                          -- почта для сравнения (credentials.email_key: Gmail без точек и +метки)
	email_verified INTEGER NOT NULL DEFAULT 0,    -- 1 — подтверждена (Google сказал email_verified или пришёл наш код)
	password_hash  TEXT,                          -- scrypt (credentials.js); NULL — пароля нет
	name           TEXT,                          -- ник как у оригинала: base64 от UTF-8; NULL — «Starver#id»
	first_name     INTEGER NOT NULL DEFAULT 0,    -- 1 — бесплатная смена ника уже потрачена
	bread          INTEGER NOT NULL DEFAULT 0,    -- золотой хлеб на счету (импорт зачисляется сюда один раз)
	kit_until      INTEGER NOT NULL DEFAULT 0,    -- набор за хлеб (рюкзак и книга при появлении) действует до, мс (shop.js)
	created        INTEGER NOT NULL,
	last_login     INTEGER NOT NULL
)`;

const LOGINS = `(
	provider    INTEGER NOT NULL,                 -- 0 Google (1 — Facebook: убран, владелец, 2026-11-27; новых таких нет)
	provider_id TEXT    NOT NULL,                 -- Google sub (тот же номер, что userid у оригинала)
	account     INTEGER NOT NULL REFERENCES accounts (id),
	created     INTEGER NOT NULL,
	PRIMARY KEY (provider, provider_id)
)`;

const table_exists = name => !!db.prepare("SELECT 1 FROM sqlite_master WHERE type = 'table' AND name = ?").get(name);
const columns = name => db.prepare("PRAGMA table_info(" + name + ")").all().map(c => c.name);

db.exec("PRAGMA journal_mode = WAL;");

// Миграция 2026-11-26: был accounts (provider, provider_id) — вход Google / Facebook прямо в аккаунте. Теперь — logins,
// у аккаунта почта и пароль. id аккаунтов не меняются: ключи входа, импорт, косметика, статистика остаются на месте.
// Порядок SQLite для перестройки таблицы: внешние ключи выключить, новая таблица, копия, старую удалить, новую переименовать
if (table_exists("accounts") && columns("accounts").includes("provider")) {
	db.exec("PRAGMA foreign_keys = OFF;");
	db.exec("BEGIN IMMEDIATE");
	try {
		db.exec(`
			CREATE TABLE accounts_new ${ACCOUNTS};
			INSERT INTO accounts_new (id, name, first_name, bread, created, last_login)
				SELECT id, name, first_name, bread, created, last_login FROM accounts;
			CREATE TABLE IF NOT EXISTS logins ${LOGINS};
			INSERT OR IGNORE INTO logins (provider, provider_id, account, created)
				SELECT provider, provider_id, id, created FROM accounts;
			DROP TABLE accounts;
			ALTER TABLE accounts_new RENAME TO accounts;
		`);
		const broken = db.prepare("PRAGMA foreign_key_check").all();
		if (broken.length) throw new Error("foreign_key_check: " + JSON.stringify(broken.slice(0, 5)));
		db.exec("COMMIT");
		console.log("[db] миграция: вход Google / Facebook — в logins, у аккаунта почта и пароль");
	} catch (e) {
		db.exec("ROLLBACK");
		throw e;
	}
}

db.exec(`
PRAGMA foreign_keys = ON;

CREATE TABLE IF NOT EXISTS accounts ${ACCOUNTS};

CREATE TABLE IF NOT EXISTS logins ${LOGINS};
CREATE INDEX IF NOT EXISTS logins_account ON logins (account);

-- Ключи входа: у клиента сам ключ (localStorage), здесь — только его SHA-256
CREATE TABLE IF NOT EXISTS sessions (
	key_hash TEXT    PRIMARY KEY,
	account  INTEGER NOT NULL REFERENCES accounts (id),
	created  INTEGER NOT NULL,
	used     INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS sessions_account ON sessions (account);

-- Импорт с оригинала: строка есть — import = 1. Один раз на наш аккаунт и один раз на аккаунт оригинала.
-- data — проверенный снимок (имя, хлеб, косметика, сезоны); профиль показывает снимок + наше (best — максимум)
CREATE TABLE IF NOT EXISTS imports (
	account     INTEGER PRIMARY KEY REFERENCES accounts (id),
	orig_type   INTEGER NOT NULL,              -- t из starve_account: 0 Google (Facebook-аккаунты оригинала не импортируются)
	orig_userid TEXT    NOT NULL,              -- i из starve_account
	data        TEXT    NOT NULL,
	created     INTEGER NOT NULL,
	UNIQUE (orig_type, orig_userid)
);

-- Наша косметика (спины): kind — 0 скин, 1 аксессуар, 2 книга, 3 рюкзак, 4 ящик; cid — id косметики (как у оригинала)
CREATE TABLE IF NOT EXISTS cosmetics (
	account INTEGER NOT NULL REFERENCES accounts (id),
	kind    INTEGER NOT NULL,
	cid     INTEGER NOT NULL,
	PRIMARY KEY (account, kind, cid)
);

-- Покупки за хлеб (shop.js): спины и набор — журнал, чтобы разбирать жалобы «заплатил — ничего не дали».
-- what — spin0…spin5 / kit0, kit1; kind, cid — что выпало (у набора — NULL)
CREATE TABLE IF NOT EXISTS purchases (
	account INTEGER NOT NULL REFERENCES accounts (id),
	what    TEXT    NOT NULL,
	bread   INTEGER NOT NULL,
	kind    INTEGER,
	cid     INTEGER,
	created INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS purchases_account ON purchases (account);

-- Очки сезонов из переноса аккаунта (снимок оригинала): по ним — ALL MODES нашего сезона (results.js, владелец, 2026-11-27:
-- перенёс — попал в total текущего сезона со своими очками; остальное в сезоне — только наши игры)
CREATE TABLE IF NOT EXISTS import_seasons (
	account INTEGER NOT NULL REFERENCES accounts (id),
	season  INTEGER NOT NULL,
	score   INTEGER NOT NULL,
	PRIMARY KEY (account, season)
);
CREATE INDEX IF NOT EXISTS import_seasons_season ON import_seasons (season);

-- Итоги жизней с игровых серверов (POST /node/results, results.js; Roadmap, этап 2, п. 8). run — от сервера, свой у каждой
-- жизни: повтор доставки не начисляет второй раз. Отсюда же лидерборды забегов (лучшие за сезон, неделю, день)
CREATE TABLE IF NOT EXISTS runs (
	run     TEXT    PRIMARY KEY,
	account INTEGER NOT NULL REFERENCES accounts (id),
	season  INTEGER NOT NULL,
	mode    INTEGER NOT NULL,              -- номер WORLD.MODE_* клиента (normal 0, vampire 3, forest 4, sea farm 7)
	score   INTEGER NOT NULL,
	kills   INTEGER NOT NULL,
	days    INTEGER NOT NULL,              -- полных дней жизни (день — 8 мин)
	death   INTEGER NOT NULL,              -- 1 — окончательная смерть, 0 — сервер остановился (жизнь прервана)
	bread   INTEGER NOT NULL DEFAULT 0,    -- начислено: за очки и за новые уровни
	created INTEGER NOT NULL
);
CREATE INDEX IF NOT EXISTS runs_board ON runs (season, mode, created);

-- Наши игры: сезон × режим (режим — номер WORLD.MODE_* клиента, он же номер в массивах сезона у оригинала)
CREATE TABLE IF NOT EXISTS stats (
	account     INTEGER NOT NULL REFERENCES accounts (id),
	season      INTEGER NOT NULL,
	mode        INTEGER NOT NULL,
	kill        INTEGER NOT NULL DEFAULT 0,
	death       INTEGER NOT NULL DEFAULT 0,
	time        INTEGER NOT NULL DEFAULT 0,
	score_total INTEGER NOT NULL DEFAULT 0,
	best_kill   INTEGER NOT NULL DEFAULT 0,
	best_time   INTEGER NOT NULL DEFAULT 0,
	best_score  INTEGER NOT NULL DEFAULT 0,
	PRIMARY KEY (account, season, mode)
);
`);

// Миграция 2026-11-27: набор за хлеб — срок у аккаунта (старые базы без столбца)
if (!columns("accounts").includes("kit_until")) {
	db.exec("ALTER TABLE accounts ADD COLUMN kit_until INTEGER NOT NULL DEFAULT 0");
	console.log("[db] миграция: accounts.kit_until (набор за хлеб)");
}

// Миграция 2026-11-29: email_key — почта для сравнения (владелец: «если почта та же — аккаунт тот же», и у Gmail с точками
// и +меткой). Столбец — старым базам; ключ — каждой почте без него (при каждом запуске: дёшево, и чинит строки, записанные
// старой версией API после отката). Несколько аккаунтов на один ключ — в лог: их сводить руками, поиск берёт меньший id
if (!columns("accounts").includes("email_key")) {
	db.exec("ALTER TABLE accounts ADD COLUMN email_key TEXT");
	console.log("[db] миграция: accounts.email_key (почта для сравнения)");
}
{
	const set_key = db.prepare("UPDATE accounts SET email_key = ? WHERE id = ?");
	for (const a of db.prepare("SELECT id, email FROM accounts WHERE email IS NOT NULL AND email_key IS NULL").all())
		set_key.run(email_key(a.email), a.id);
	db.exec("CREATE INDEX IF NOT EXISTS accounts_email_key ON accounts (email_key)");
	const twins = db.prepare("SELECT email_key, GROUP_CONCAT(id) AS ids FROM accounts WHERE email_key IS NOT NULL GROUP BY email_key HAVING COUNT(*) > 1").all();
	for (const t of twins) console.warn("[db] одна почта у нескольких аккаунтов (email_key), свести руками:", t.ids);
}

// Миграция 2026-11-27: очки сезонов уже перенесённых аккаунтов — из снимков в import_seasons (один раз: таблица пуста)
if (!db.prepare("SELECT 1 FROM import_seasons LIMIT 1").get()) {
	const add = db.prepare("INSERT OR IGNORE INTO import_seasons (account, season, score) VALUES (?, ?, ?)");
	let n = 0;
	for (const row of db.prepare("SELECT account, data FROM imports").all()) {
		let snap = null;
		try { snap = JSON.parse(row.data); } catch (e) { continue; }
		(snap && Array.isArray(snap.seasons) ? snap.seasons : []).forEach((s, season) => {
			if (s && Number.isSafeInteger(s.score) && s.score > 0) { add.run(row.account, season, s.score); n++; }
		});
	}
	if (n) console.log("[db] миграция: очки сезонов перенесённых аккаунтов → import_seasons:", n);
}

// Всё внутри fn — одной транзакцией (ошибка — откат)
function transaction(fn) {
	db.exec("BEGIN IMMEDIATE");
	try {
		const result = fn();
		db.exec("COMMIT");
		return result;
	} catch (e) {
		db.exec("ROLLBACK");
		throw e;
	}
}

module.exports = { db, transaction };
