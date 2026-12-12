"use strict";
// Косметика клиента для API (frontend/graphics/flat.js, COSMETICS — вся косметика оригинала с его id) → api/cosmetics.json:
//   skins, accessories, books, bags, crates — id по возрастанию: белый список импорта (Roadmap, этап 1, п. 2; original.js);
//   order — те же списки в порядке клиента: [id, редкость] на позиции (handshake шлёт позицию, не id) — какая косметика
//           бесплатная, что выпадает на колесе спинов, что можно надеть (shop.js; владелец, 2026-11-27).
// Поменял косметику в клиенте — запустить снова и залить cosmetics.json с API:
//   node api/tools/gen_cosmetics.js
const fs = require("fs");
const path = require("path");

const FLAT = path.join(__dirname, "..", "..", "frontend", "graphics", "flat.js");
const OUT = path.join(__dirname, "..", "cosmetics.json");
// Раздел клиента → ключ профиля оригинала (как COSMETIC_KEYS в original.js)
const SECTIONS = { SKIN: "skins", ACCESSORY: "accessories", BOOK: "books", BAG: "bags", CRATE: "crates" };
// RARITY клиента (flat.js): FREE 0 … REIDITE 6, SPECIAL 7, LEVEL 8
const RARITY = { FREE: 0, WOOD: 1, STONE: 2, GOLD: 3, DIAMOND: 4, AMETHYST: 5, REIDITE: 6, SPECIAL: 7, LEVEL: 8 };

const lines = fs.readFileSync(FLAT, "utf8").split(/\r?\n/);
const start = lines.findIndex(l => /^\s*COSMETICS\s*=\s*\{\s*$/.test(l));
if (start < 0) throw new Error("COSMETICS = { не найден в " + FLAT);

const order = { skins: [], accessories: [], books: [], bags: [], crates: [] };
let section = null, depth = 0;
for (let i = start; i < lines.length; i++) {
	const line = lines[i].replace(/\/\/.*$/, "");          // закомментированное — не косметика
	const head = /^\s*(SKIN|ACCESSORY|BOOK|BAG|CRATE)\s*:\s*\[/.exec(line);
	if (head) section = SECTIONS[head[1]];
	const id = /\{\s*id\s*:\s*(\d+)\s*,/.exec(line);
	if (section && id) {
		const rarity = /rarity\s*:\s*RARITY\.([A-Z]+)/.exec(line);
		if (!rarity || !(rarity[1] in RARITY)) throw new Error("нет редкости: " + line.trim().slice(0, 100));
		order[section].push([Number(id[1]), RARITY[rarity[1]]]);
	}
	depth += (line.match(/\{/g) || []).length - (line.match(/\}/g) || []).length;
	if (i > start && depth <= 0) break;                    // конец COSMETICS = { … }
}

const out = {};
for (const key of Object.keys(order)) {
	const ids = [...new Set(order[key].map(e => e[0]))].sort((a, b) => a - b);
	if (ids.length !== order[key].length) console.log("[!] повторы id в", key);
	if (ids.length === 0) throw new Error("пустой список " + key);
	out[key] = ids;
}
out.order = order;
fs.writeFileSync(OUT, JSON.stringify(out) + "\n");
console.log(OUT, Object.entries(order).map(([k, v]) => k + " " + v.length).join(", "));
