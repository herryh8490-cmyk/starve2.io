"use strict";
// Список серверов (владелец, 2026-11-26): как list у оригинала, плюс адрес ноды. Игровые процессы раз в 5 с шлют свой онлайн
// (POST /node/heartbeat, секрет NODE_SECRET): Франкфурт — напрямую на 127.0.0.1:3002, Атланта — на https://api.starve2.io через
// Cloudflare (до релиза с кукой s2pass). Нет heartbeat 15 с — сервера нет в списке. Всё — в памяти: перезапуск API — список
// снова соберётся за 5 с.
//
// Ответ GET /list — формат оригинала: [{ n: регион, l: [[имя, регион, режим, онлайн, подпись, 0, ws], …], p: [] }, …]
//   имя — pvp1 / vampires1 / legacy1 / experimental1 (как у оригинала), режим — номер WORLD.MODE_* клиента, подпись — как у
//   оригинала («Frankfurt Sea Farm» у sea farm, у остальных пусто); шестое число у оригинала есть (888, 7095…), что это — не
//   знаем, у нас 0; седьмое — наше: адрес wss://<регион>.<GAME_DOMAIN>/ws/<режим>. p (частные серверы) — у нас нет.
const crypto = require("crypto");
const config = require("./config");

// Режим процесса (его --mode) → номер режима клиента, имя у оригинала, путь на ноде (nginx: frankfurt.conf, atlanta.conf)
const MODES = {
	normal:  { mode: 0, name: "pvp",          path: "normal",  label: "" },
	vampire: { mode: 3, name: "vampires",     path: "vampire", label: "" },
	forest:  { mode: 4, name: "legacy",       path: "forest",  label: "" },
	seafarm: { mode: 7, name: "experimental", path: "seafarm", label: "Sea Farm" },
};
const ORDER = ["normal", "forest", "vampire", "seafarm"];   // порядок в списке — как у оригинала: pvp, legacy, vampires, experimental

const live = new Map();   // "регион/режим" → { online, max, at }
let cache = { text: "", at: 0 };

const secret_hash = config.NODE_SECRET ? crypto.createHash("sha256").update(config.NODE_SECRET).digest() : null;

// Заголовок Authorization: Bearer <NODE_SECRET> — тот ли секрет (сравнение без утечки по времени)
function node_authorized(header) {
	if (!secret_hash || typeof header !== "string" || !header.startsWith("Bearer ")) return false;
	const got = crypto.createHash("sha256").update(header.slice(7)).digest();
	return crypto.timingSafeEqual(got, secret_hash);
}

// heartbeat: { region, mode, online, max } → { ok: 1 } или { error: "format" }
function heartbeat(body) {
	const b = body && typeof body === "object" ? body : {};
	const region = typeof b.region === "string" ? b.region : "";
	const online = Number(b.online), max = Number(b.max);
	if (!config.GAME_REGIONS.includes(region) || !MODES[b.mode]) return { error: "format" };
	if (!Number.isSafeInteger(online) || online < 0 || online > 10000) return { error: "format" };
	if (!Number.isSafeInteger(max) || max < 1 || max > 10000) return { error: "format" };
	const key = region + "/" + b.mode;
	if (!live.has(key)) console.log("[servers] в сети:", key);
	live.set(key, { online, max, at: Date.now() });
	cache.at = 0;
	return { ok: 1 };
}

function capital(s) { return s.charAt(0).toUpperCase() + s.slice(1); }

// Ответ GET /list (строка JSON), пересобирается не чаще раза в секунду
function list_json() {
	const now = Date.now();
	if (cache.text && now - cache.at < 1000) return cache.text;
	const out = config.GAME_REGIONS.map(region => {
		const l = [];
		for (const name of ORDER) {
			const key = region + "/" + name;
			const s = live.get(key);
			if (!s) continue;
			if (now - s.at > config.HEARTBEAT_TTL_MS) {
				live.delete(key);
				console.log("[servers] пропал (нет heartbeat", config.HEARTBEAT_TTL_MS / 1000, "с):", key);
				continue;
			}
			const m = MODES[name];
			l.push([m.name + "1", region, m.mode, s.online, m.label ? capital(region) + " " + m.label : "", 0,
				"wss://" + region + "." + config.GAME_DOMAIN + "/ws/" + m.path]);
		}
		return { n: region, l, p: [] };
	});
	cache = { text: JSON.stringify(out), at: now };
	return cache.text;
}

module.exports = { node_authorized, heartbeat, list_json, enabled: () => !!secret_hash };
