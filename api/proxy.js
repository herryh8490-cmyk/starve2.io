"use strict";
// Запросы к оригиналу (импорт) — только через прокси (владелец, 2026-11-26): IP VPS оригиналу не показываем, и его
// лимиты при массовом импорте ложатся на прокси, а не на сервер.
//   IMPORT_PROXY_URL — http://user:pass@host:port, https://user:pass@host:port, socks5://user:pass@host:port
//                      (socks5h — и DNS через прокси; логин и пароль с особыми знаками — в URL-кодировке: @ → %40).
//                      Пул (владелец, 2026-12-01: резидентские прокси, 100 портов; 2026-12-05 — другие, 1000 портов, только
//                      SOCKS5: socks5h://…@хост:10000-10999, ровно MAX_POOL) — диапазон портов
//                      http://user:pass@host:10000-10099 и / или несколько адресов через запятую. Запросы идут по кругу,
//                      со случайного места: каждый следующий — через следующий адрес, повтор — уже через другой.
//   ALLOW_DIRECT_IMPORT=1 — без прокси, напрямую с IP этой машины: только для отладки у себя.
// Не задан ни один — импорт выключен ({ error: "proxy" }), напрямую ни одного запроса не уходит.
// Ключ игрока прокси не видит: запрос к https://token.starve.io идёт внутри TLS (CONNECT / SOCKS — туннель).
const https = require("https");
const { HttpsProxyAgent } = require("https-proxy-agent");
const { SocksProxyAgent } = require("socks-proxy-agent");
const config = require("./config");

const MAX_POOL = 1000;  // больше адресов в пуле не берём (опечатка в диапазоне портов — не 60 000 агентов)
let agents = [];      // через что ходить, по кругу; пусто — прокси нет
let next_agent = 0;
let direct = false;   // разрешено напрямую (ALLOW_DIRECT_IMPORT=1)
let status = "";      // для лога при старте — без логина и пароля

// Строка IMPORT_PROXY_URL → список URL: через запятую, «host:A-B» — порты от A до B. null — что-то не так
function expand_proxy_urls(value) {
	const out = [];
	for (const part of value.split(",").map(s => s.trim()).filter(Boolean)) {
		const range = /^(.*):(\d{1,5})-(\d{1,5})\/?$/.exec(part);
		if (range) {
			const from = Number(range[2]), to = Number(range[3]);
			if (!(from >= 1 && to <= 65535 && from <= to) || out.length + (to - from + 1) > MAX_POOL) return null;
			for (let p = from; p <= to; p++) out.push(range[1] + ":" + p);
		} else out.push(part);
		if (out.length > MAX_POOL) return null;
	}
	return out.length ? out : null;
}

(function setup() {
	if (config.IMPORT_PROXY_URL) {
		const list = expand_proxy_urls(config.IMPORT_PROXY_URL);
		if (!list) { status = "IMPORT_PROXY_URL — пусто или неверный диапазон портов, импорт выключен"; return; }
		const where = new Set();
		for (const item of list) {
			let url;
			try { url = new URL(item); } catch (e) { status = "IMPORT_PROXY_URL — не URL, импорт выключен"; agents = []; return; }
			if (url.protocol === "http:" || url.protocol === "https:") agents.push(new HttpsProxyAgent(url, { keepAlive: true }));
			else if (/^socks(4a?|5h?)?:$/.test(url.protocol)) agents.push(new SocksProxyAgent(url));
			else { status = "IMPORT_PROXY_URL: " + url.protocol + " не поддерживается (http, https, socks5), импорт выключен"; agents = []; return; }
			where.add(url.protocol + "//" + url.hostname);
		}
		next_agent = Math.floor(Math.random() * agents.length);
		status = "импорт с оригинала — через прокси " + [...where].join(", ") +
			(agents.length > 1 ? " (" + agents.length + " адресов, по кругу)" : "");
		return;
	}
	if (config.ALLOW_DIRECT_IMPORT) {
		direct = true;
		status = "ALLOW_DIRECT_IMPORT=1 — импорт идёт напрямую с IP этой машины (только для отладки)";
		return;
	}
	status = "IMPORT_PROXY_URL не задан — импорт выключен";
})();

// Можно ли сейчас ходить к оригиналу
function can_fetch() { return agents.length > 0 || direct; }

// Следующий адрес пула (по кругу); без прокси — undefined (напрямую, только ALLOW_DIRECT_IMPORT)
function take_agent() {
	if (!agents.length) return undefined;
	const a = agents[next_agent];
	next_agent = (next_agent + 1) % agents.length;
	return a;
}

// GET по https через прокси: { status, text }. Без редиректов, с пределом размера и общим таймаутом
function get_text(url, { timeout = 10000, limit = 512 * 1024 } = {}) {
	if (!can_fetch()) return Promise.reject(new Error("no proxy"));
	return new Promise((resolve, reject) => {
		let finished = false;
		let req = null;
		const finish = (err, value) => {
			if (finished) return;
			finished = true;
			clearTimeout(timer);
			if (err) { if (req) req.destroy(); reject(err); } else resolve(value);
		};
		const timer = setTimeout(() => finish(new Error("timeout")), timeout);
		req = https.get(url, { agent: take_agent(), headers: { "User-Agent": "Mozilla/5.0", Accept: "application/json" } }, (res) => {
			const chunks = [];
			let size = 0;
			res.on("data", (c) => {
				size += c.length;
				if (size > limit) return finish(new Error("response too large"));
				chunks.push(c);
			});
			res.on("end", () => finish(null, { status: res.statusCode, text: Buffer.concat(chunks).toString("utf8") }));
			res.on("error", finish);
			res.on("close", () => finish(new Error("closed")));
		});
		req.on("error", finish);
	});
}

module.exports = { can_fetch, get_text, status: () => status, pool_size: () => agents.length, expand_proxy_urls };
