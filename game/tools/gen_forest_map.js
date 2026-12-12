// Карта режима Forest (у клиента — WORLD.MODE_LEGACY, 4) для сервера.
//
// Клиент в LEGACY карту сервера не берёт: строит её сам (world.generate_world) из handshake — зерно [19], размер [20] × [21],
// острова [22]. Чтобы сервер знал те же деревья, камни и реки, этот скрипт запускает ТОТ ЖЕ код генерации, вырезанный из
// frontend/world/world.js и frontend/utils/rng.js (не копия: правка генератора в клиенте попадёт и сюда), и пишет карту
// в формате maps/default.json. Зерно, размер и острова уходят в карту записью [3, "world", w, h, зерно, острова] — сервер
// шлёт их в handshake, поэтому клиент построит ровно эту карту. Сменил зерно или размер — пересобрать карту и перезапустить
// сервер.
//
// Запуск (из корня проекта):
//   node backend/game/tools/gen_forest_map.js [зерно] [ширина] [высота] [острова] > backend/game/maps/forest.json
// По умолчанию 35751 154 154 6 (владелец, 2026-11-22: 154 × 154 — лес почти на всю карту; островов при таком море нет).

"use strict";
const fs = require("fs");
const path = require("path");

const ROOT = path.resolve(__dirname, "../../..");
const WORLD_JS = fs.readFileSync(path.join(ROOT, "frontend/world/world.js"), "utf8");
const RNG_JS = fs.readFileSync(path.join(ROOT, "frontend/utils/rng.js"), "utf8");

const SEED = parseInt(process.argv[2] || "35751", 10);
const NW = parseInt(process.argv[3] || "154", 10);
const NH = parseInt(process.argv[4] || "154", 10);
const ISLANDS = parseInt(process.argv[5] || "6", 10);
if (!(SEED > 0) || !(NW > 0) || !(NH > 0) || !(ISLANDS >= 0)) {
	console.error("usage: node gen_forest_map.js [seed > 0] [w] [h] [islands]");
	process.exit(1);
}

// Вырезать функцию из исходника: от заголовка до парной закрывающей скобки (строки и комментарии пропускаются)
function extract(src, header) {
	const start = src.indexOf(header);
	if (start < 0) throw new Error("not found: " + header);
	if (src.indexOf(header, start + header.length) >= 0) throw new Error("not unique: " + header);
	let i = src.indexOf("{", start), depth = 0;
	for (; i < src.length; i++) {
		const c = src[i];
		if (c === "/" && src[i + 1] === "/") { i = src.indexOf("\n", i); continue; }
		if (c === "/" && src[i + 1] === "*") { i = src.indexOf("*/", i) + 1; continue; }
		if (c === '"' || c === "'") {
			for (i++; src[i] !== c; i++) if (src[i] === "\\") i++;
			continue;
		}
		if (c === "{") depth++;
		else if (c === "}" && --depth === 0) return src.slice(start, i + 1);
	}
	throw new Error("unbalanced: " + header);
}

// Функции генерации: локальные — как есть, методы world (this.X = function) — как world.X
const LOCAL = ["add_biome", "add_sea_biome", "try_to_add_biome", "add_lava", "add_river_line", "add_oasis", "add_river",
	"render_river", "add_dragon_resources", "add_winter_resources", "add_desert_resources", "add_lava_resources",
	"add_forest_resources_v2", "add_forest_resources", "render_corner", "add_resources", "inside_map",
	"add_single_river", "render_single_resource"];
const METHODS = ["Biome", "dist_from_biome", "add_island", "add_islands", "generate_world"];

let code = "";
for (const name of LOCAL) code += extract(WORLD_JS, "function " + name + " (") + "\n";
for (const name of METHODS) code += "world." + extract(WORLD_JS, "this." + name + " = function").slice(5) + "\n";

const body = `
	var world = {
		nw: NW, nh: NH, islands: ISLANDS, mode: WORLD.MODE_LEGACY, custom_map: 0, biomes: [],
		BIOME_FOREST: 0, BIOME_WINTER: 1, BIOME_LAVA: 2, BIOME_DRAGON: 3, BIOME_SEA: 4, BIOME_DESERT: 10,
		RNG: new RNG.Random (),
		map_wrapper: function () {},
	};
	var MAP, ___MAP___ = 0;
	function render_minimap () {}
	function render_all_resources_minimap () {}
	function add_resource_minimap () {}
	${code}
	var islands = [];
	var add_island = world.add_island;
	world.add_island = function (type, x, y) { islands.push ([type, x, y]); return add_island.call (world, type, x, y); };
	world.generate_world (SEED);
	return { MAP: MAP, biomes: world.biomes, islands: islands };
`;

const RNG = new Function(RNG_JS + "\nreturn RNG;")();
const WORLD = { MODE_PVP: 0, MODE_HUNGER_GAMES: 1, MODE_ZOMBIES: 2, MODE_VAMPIRES: 3, MODE_LEGACY: 4, MODE_BR: 5,
	MODE_COMMUNITY: 6, MODE_EXPERIMENTAL: 7, BIOME_FOREST: 0 };
const Utils = { intersect_aabb: function () { throw new Error("intersect_aabb: not used in LEGACY"); } };
const out = new Function("RNG", "WORLD", "Utils", "NW", "NH", "ISLANDS", "SEED", body)(RNG, WORLD, Utils, NW, NH, ISLANDS, SEED);

// В формат сервера (load_map): [0, биом, x, y, w, h, пляжи], [1, тип, подтип, x, y, 1], [1, "r", x, y, течение],
// [1, "la", подтип, x, y], [2, "isl", тип, x, y, 0]. Море — всё вне биомов, его не пишем
const NAMES = { 0: "FOREST", 1: "WINTER", 2: "LAVA", 3: "DRAGON", 10: "DESERT" };
const map = [[3, "world", NW, NH, SEED, ISLANDS]];
for (const b of out.biomes) {
	if (NAMES[b.t] === undefined) continue;
	map.push([0, NAMES[b.t], b.x1 / 100, b.y1 / 100, b.w / 100, b.h / 100, b.v]);
}
for (const [type, x, y] of out.islands) map.push([2, "isl", type, x, y, 0]);
const count = {};
for (let i = 0; i < NH; i++) {
	const row = out.MAP.tiles[i];
	if (!row) continue;
	for (let j = 0; j < NW; j++) {
		const tile = row[j];
		if (!tile) continue;
		for (const type of Object.keys(tile)) {
			if (type === "r" || type === "isl" || type === "iblk") continue;   // река — вместе с "wtb", песок — из "isl"
			if (type === "wtb") {
				// Вода: река (течение 1) или оазис (0); концы реки — вода без русла, стоячая
				map.push([1, "r", j, i, tile.r ? tile.r.current : 0]);
				count.wtb = (count.wtb || 0) + 1;
				continue;
			}
			tile[type].forEach(function (v, subtype) {
				if (!v) return;
				map.push(type === "la" ? [1, "la", subtype, j, i] : [1, type, subtype, j, i, 1]);
				count[type] = (count[type] || 0) + 1;
			});
		}
	}
}

process.stdout.write("[" + map.map(function (e) { return JSON.stringify(e); }).join(",") + "]\n");
console.error("seed " + SEED + ", " + NW + " x " + NH + ", islands " + out.islands.length + ": " + JSON.stringify(count));
