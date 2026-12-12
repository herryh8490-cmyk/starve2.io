"use strict";
// Магазин за золотой хлеб и косметика в игре (владелец, 2026-11-27; Roadmap, этап 2 — «Аккаунт в игре»):
//  - спины (buy_spin): колёса клиента (ui.js, create_spin) — 4 сектора 3 / 10 / 30 / 57 %, у сектора своя редкость. Выпала
//    редкость — предмет этой редкости, которого у игрока ещё нет; все такие уже есть — любой этой редкости, повтором (владелец)
//  - набор за хлеб (buy_kit): 300 — 1 ч, 600 — 24 ч; пока действует, при каждом появлении в любом режиме — рюкзак и книга
//    (server.cpp, по токену захода). Квесты не проваливает и кит за очки не заменяет (владелец)
//  - что можно надеть в игре (game_profile → токен захода, join.js): гость — только бесплатное (FREE: 4 скина, 5 аксессуаров
//    вместе с «никаким», 2 ящика, 2 рюкзака, 1 книга — владелец), вошедший — бесплатное, своё (импорт и спины) и медали уровня
//    (их сервер сам сверяет с уровнем)
const crypto = require("crypto");
const { db, transaction } = require("./db");
const accounts = require("./accounts");
const COSMETICS = require("./cosmetics.json").order;   // позиция клиента → [id, редкость] (api/tools/gen_cosmetics.js)

const KINDS = ["skins", "accessories", "books", "bags", "crates"];   // номер = kind в таблице cosmetics (original.COSMETIC_KEYS)
const R = { FREE: 0, WOOD: 1, STONE: 2, GOLD: 3, DIAMOND: 4, AMETHYST: 5, REIDITE: 6, SPECIAL: 7, LEVEL: 8 };   // RARITY клиента
const SPIN_TYPE = [0, 1, 3, 2, 4];   // kind → type для play_spin клиента: 0 скин, 1 аксессуар, 2 рюкзак, 3 книга, 4 ящик

// Колёса — как рисует клиент (ui.js, create_spin): сектора по часовой от верха, [редкость, доля в %]. Стрелка встаёт на
// rand · 2π по часовой от верха (play_spin), поэтому rand — внутри сектора выпавшей редкости
const WHEEL_A = [[R.DIAMOND, 3], [R.GOLD, 10], [R.STONE, 30], [R.WOOD, 57]];
const WHEEL_B = [[R.AMETHYST, 3], [R.DIAMOND, 10], [R.GOLD, 30], [R.STONE, 57]];
const WHEEL_C = [[R.REIDITE, 3], [R.AMETHYST, 10], [R.DIAMOND, 30], [R.GOLD, 57]];
// Номер — spin из buySpin клиента (ui.js, кнопки колёс): 0…2 — скины за 100 / 300 / 600, 3…5 — custom (аксессуары, рюкзаки,
// книги, ящики) за 50 / 150 / 300 (todo.md: «кастом — вдвое дешевле»)
const SPINS = [
	{ price: 100, kinds: [0], wheel: WHEEL_A },
	{ price: 300, kinds: [0], wheel: WHEEL_B },
	{ price: 600, kinds: [0], wheel: WHEEL_C },
	{ price: 50, kinds: [1, 2, 3, 4], wheel: WHEEL_A },
	{ price: 150, kinds: [1, 2, 3, 4], wheel: WHEEL_B },
	{ price: 300, kinds: [1, 2, 3, 4], wheel: WHEEL_C },
];
// Набор за хлеб: buyKit (0, 300) и buyKit (1, 600) клиента
const KITS = [{ price: 300, ms: 3600 * 1000 }, { price: 600, ms: 24 * 3600 * 1000 }];

const q = {
	bread_take: db.prepare("UPDATE accounts SET bread = bread - ? WHERE id = ? AND bread >= ?"),
	wallet:     db.prepare("SELECT bread, kit_until FROM accounts WHERE id = ?"),
	kit_set:    db.prepare("UPDATE accounts SET kit_until = ? WHERE id = ?"),
	cosmetic:   db.prepare("INSERT OR IGNORE INTO cosmetics (account, kind, cid) VALUES (?, ?, ?)"),
	log:        db.prepare("INSERT INTO purchases (account, what, bread, kind, cid, created) VALUES (?, ?, ?, ?, ?, ?)"),
};

// Спин: { rand, type, id, bread } (как ответ buySpin оригинала + остаток хлеба) или { error: "spin" | "bread" }
function buy_spin(acc, spin) {
	const s = Number.isInteger(spin) ? SPINS[spin] : undefined;
	if (!s) return { error: "spin" };
	const roll = crypto.randomInt(100);   // 0…99 — сектор по долям колеса
	let from = 0, sector = 0;
	while (roll >= from + s.wheel[sector][1]) from += s.wheel[sector++][1];
	const [rarity, size] = s.wheel[sector];
	const rand = (from + size * (0.1 + 0.8 * crypto.randomInt(1000) / 1000)) / 100;   // не на границе секторов
	const owned = accounts.owned_sets(acc);
	const pool = [], fresh = [];
	for (const kind of s.kinds)
		for (const [id, r] of COSMETICS[KINDS[kind]])
			if (r === rarity) { pool.push([kind, id]); if (!owned[kind].has(id)) fresh.push([kind, id]); }
	if (!pool.length) return { error: "spin" };
	const list = fresh.length ? fresh : pool;
	const [kind, cid] = list[crypto.randomInt(list.length)];
	return transaction(() => {
		if (q.bread_take.run(s.price, acc.id, s.price).changes !== 1) return { error: "bread" };
		q.cosmetic.run(acc.id, kind, cid);
		q.log.run(acc.id, "spin" + spin, s.price, kind, cid, Date.now());
		return { rand, type: SPIN_TYPE[kind], id: cid, bread: q.wallet.get(acc.id).bread };
	});
}

// Набор за хлеб: { kit: мс до конца, bread } или { error: "kit" | "bread" }. Купил, пока действует, — срок продлевается
function buy_kit(acc, kit) {
	const k = Number.isInteger(kit) ? KITS[kit] : undefined;
	if (!k) return { error: "kit" };
	return transaction(() => {
		if (q.bread_take.run(k.price, acc.id, k.price).changes !== 1) return { error: "bread" };
		const now = Date.now();
		const row = q.wallet.get(acc.id);
		const until = Math.max(now, row.kit_until) + k.ms;
		q.kit_set.run(until, acc.id);
		q.log.run(acc.id, "kit" + kit, k.price, null, null, now);
		return { kit: until - now, bread: row.bread };
	});
}

// Смена ника (владелец, 2026-11-27): первая — бесплатно, дальше — 300 хлеба. Ник — 1…16 знаков (поле профиля и ник в игре),
// без управляющих, без < >, без пробелов по краям, не «Starver#…» (так клиент показывает ник по умолчанию — подделка).
// Хранится как у оригинала — base64 от UTF-8 (accounts.name), first_name = 1 — бесплатная смена потрачена
const NAME_PRICE = 300;
q.name_free = db.prepare("UPDATE accounts SET name = ?, first_name = 1 WHERE id = ? AND first_name = 0");
q.name_paid = db.prepare("UPDATE accounts SET name = ?, bread = bread - ? WHERE id = ? AND first_name = 1 AND bread >= ?");

function clean_nickname(value) {
	if (typeof value !== "string" || value.length > 200) return null;
	const text = value.trim();
	const length = Array.from(text).length;
	if (length < 1 || length > 16 || /[\u0000-\u001f\u007f-\u009f<>]/.test(text) || /starver#/i.test(text)) return null;
	return text;
}

// { name: base64, firstName: 1, bread, price } или { error: "name" | "bread" }
function change_name(acc, value) {
	const text = clean_nickname(value);
	if (!text) return { error: "name" };
	const name = Buffer.from(text, "utf8").toString("base64");
	return transaction(() => {
		let price = 0;
		if (q.name_free.run(name, acc.id).changes !== 1) {
			price = NAME_PRICE;
			if (q.name_paid.run(name, price, acc.id, price).changes !== 1) return { error: "bread" };
		}
		q.log.run(acc.id, "name", price, null, null, Date.now());
		return { name, firstName: 1, bread: q.wallet.get(acc.id).bread, price };
	});
}

// Что игрок наденет в игре и что ему положено (токен захода, join.js). sel — выбор клиента: позиции COSMETICS, как в
// handshake (skin, accessory, bag, book, crate, dead). Не своё и не бесплатное — 0 (позиция 0 во всех списках бесплатная)
function game_profile(acc, sel) {
	sel = sel && typeof sel === "object" ? sel : {};
	const owned = acc ? accounts.owned_sets(acc) : null;
	const pick = (kind, value) => {
		const list = COSMETICS[KINDS[kind]];
		const pos = Number(value);
		if (!Number.isInteger(pos) || pos < 0 || pos >= list.length) return 0;
		const [id, rarity] = list[pos];
		if (rarity === R.FREE) return pos;
		if (!acc) return 0;
		if (rarity === R.LEVEL) return pos;   // медаль уровня — сервер сверит с уровнем (accessory_required_level)
		return owned[kind].has(id) ? pos : 0;
	};
	return {
		account: acc ? acc.id : 0,
		level: acc ? accounts.level_of(acc) : 0,   // гость — 0: клиент уровень у ника не рисует (как у оригинала; владелец)
		kit: acc && accounts.kit_left(acc) > 0 ? 1 : 0,
		skin: pick(0, sel.skin), accessory: pick(1, sel.accessory), bag: pick(3, sel.bag), book: pick(2, sel.book),
		crate: pick(4, sel.crate), dead: pick(4, sel.dead),   // ящик смерти — из того же списка, что ящик
	};
}

module.exports = { buy_spin, buy_kit, change_name, game_profile, SPINS, KITS, NAME_PRICE };
