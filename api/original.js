"use strict";
// Импорт с оригинала. Игрок приносит строку starve_account из localStorage starve.io:
//   {"t": 0 Google / 1 Facebook, "i": userid, "k": последние 50 знаков токена входа, "d": дата}
// С ней новый клиент оригинала входит без Google: restore?userid=<i>&token=<k> → профиль, как у login
// (debug/original_gapi_auth2_login*.json). Профиль пришёл — ключ настоящий: это и есть доказательство владения.
// Клиент статистику нам не присылает — берём сами у оригинала и проверяем каждое поле; лишнее (kit, privateServer*,
// баны и что ещё появится) отбрасываем. Импортируются только Google-аккаунты оригинала (t = 0; владелец, 2026-11-27:
// Facebook убран) — t = 1 распознаётся, чтобы ответить понятной ошибкой (accounts.js, «facebook»).
const config = require("./config");
const { ID_RE } = require("./verify");
const proxy = require("./proxy");   // к оригиналу — только через прокси (IMPORT_PROXY_URL)

const KEY_RE = /^[A-Za-z0-9_\-]{20,100}$/;

const MAX_BREAD = 1e9;
const MAX_NUMBER = 1e13;                     // очки, время, убийства в сезоне
const MAX_COSMETIC_ID = 1023;                // у нас косметика до 305 (frontend/graphics/flat.js)
const MAX_SEASONS = 64;
const MAX_MODES = 32;                        // у оригинала 10 режимов в каждом массиве сезона
const SEASON_ARRAYS = ["kill", "death", "time", "scoreTotal", "bestKill", "bestTime", "bestScore"];
const COSMETIC_KEYS = ["skins", "accessories", "books", "bags", "crates"];   // номер = kind в таблице cosmetics

// Белый список косметики (Roadmap, этап 1, п. 2): id, которые есть у нас в клиенте (COSMETICS в frontend/graphics/flat.js →
// api/cosmetics.json, api/tools/gen_cosmetics.js). Чего нет в списке — не переносим (у нас его нельзя ни надеть, ни показать)
const KNOWN_COSMETICS = (() => {
	const data = JSON.parse(require("fs").readFileSync(require("path").join(__dirname, "cosmetics.json"), "utf8"));
	const out = {};
	for (const key of COSMETIC_KEYS) {
		if (!Array.isArray(data[key]) || !data[key].every(id => Number.isSafeInteger(id) && id >= 0 && id <= MAX_COSMETIC_ID))
			throw new Error("api/cosmetics.json: плохой список " + key + " — пересобрать: node api/tools/gen_cosmetics.js");
		out[key] = new Set(data[key]);
	}
	return out;
})();

const is_count = (v, max) => Number.isSafeInteger(v) && v >= 0 && v <= max;

// Строка (как скопирована из консоли, можно в кавычках) или объект → { t, i, k } или null
function parse_key(input) {
	let v = input;
	if (typeof v === "string") {
		v = v.trim();
		if (v.length > 1000) return null;
		if (v.length >= 2 && (v[0] === "'" || v[0] === '"') && v[v.length - 1] === v[0] && v[1] === "{") v = v.slice(1, -1);
		try { v = JSON.parse(v); } catch (e) { return null; }
	}
	if (!v || typeof v !== "object" || Array.isArray(v)) return null;
	const t = v.t, i = String(v.i === undefined ? "" : v.i), k = String(v.k === undefined ? "" : v.k);
	if ((t !== 0 && t !== 1) || !ID_RE.test(i) || !KEY_RE.test(k)) return null;
	return { t, i, k };
}

// Ник оригинала: «Starver#N» (не менял) или base64 от UTF-8. Берём только свой: 1…20 знаков, без управляющих
// и пробелов по краям (как у смены ника в клиенте). Иначе null — остаётся наш.
function clean_name(name) {
	if (typeof name !== "string" || name.length > 200 || name.indexOf("Starver#") === 0) return null;
	if (!/^[A-Za-z0-9+/]+={0,2}$/.test(name)) return null;
	const text = Buffer.from(name, "base64").toString("utf8");
	const strip = s => s.replace(/=+$/, "");
	if (strip(Buffer.from(text, "utf8").toString("base64")) !== strip(name)) return null;   // битый UTF-8
	const length = Array.from(text).length;
	if (length < 1 || length > 20 || text.trim() !== text || /[\u0000-\u001f\u007f-\u009f]/.test(text)) return null;
	return name;
}

// Ответ оригинала → снимок { name, firstName, bread, cosmetics: { skins: [id…], … }, seasons: [...] } или null.
// Любое поле не того вида (кроме ника) — отказ целиком: значит, ответ не тот, что мы знаем. Косметика правильного вида, но
// не из белого списка (KNOWN_COSMETICS) — отбрасывается поштучно, её число — в snap.unknown (в лог, в базу не идёт)
function validate(d) {
	if (!d || typeof d !== "object" || Array.isArray(d)) return null;
	if (!is_count(d.bread, MAX_BREAD)) return null;

	const cosmetics = {};
	let unknown = 0;
	for (const key of COSMETIC_KEYS) {
		const list = d[key] === undefined ? [] : d[key];
		if (!Array.isArray(list) || list.length > MAX_COSMETIC_ID + 1) return null;
		const ids = [];
		for (let id = 0; id < list.length; id++) {
			const v = list[id];
			if (v === null || v === 0 || v === false) continue;
			if (!(v === true || (typeof v === "number" && Number.isFinite(v) && v > 0))) return null;
			if (KNOWN_COSMETICS[key].has(id)) ids.push(id);
			else unknown++;
		}
		cosmetics[key] = ids;
	}

	if (!Array.isArray(d.seasons) || d.seasons.length < 1 || d.seasons.length > MAX_SEASONS) return null;
	const seasons = [];
	for (const s of d.seasons) {
		if (!s || typeof s !== "object" || Array.isArray(s) || !is_count(s.score, MAX_NUMBER)) return null;
		const out = { score: s.score };
		for (const key of SEASON_ARRAYS) {
			const list = s[key];
			if (!Array.isArray(list) || list.length > MAX_MODES || !list.every(v => is_count(v, MAX_NUMBER))) return null;
			out[key] = list.slice();
		}
		seasons.push(out);
	}

	// Набор за хлеб (владелец, 2026-11-27: «у кого кит на 15 дней — перенести обязательно»): kit у login оригинала — сколько мс
	// ещё действует (отрицательное — истёк: -26363517658). Не число — просто без набора; больше года — год
	const kit = typeof d.kit === "number" && Number.isFinite(d.kit) && d.kit > 0 ? Math.min(Math.floor(d.kit), MAX_KIT_MS) : 0;

	return { name: clean_name(d.name), firstName: Number(d.firstName) > 0 ? 1 : 0, bread: d.bread, cosmetics, seasons, kit, unknown };
}
const MAX_KIT_MS = 366 * 24 * 3600 * 1000;

// Запросы к оригиналу через прокси (Roadmap, этап 1, п. 2: медленный или упавший прокси не должен вешать API):
//   одновременно — не больше ORIGINAL_PARALLEL, лишним сразу { error: "crowded" };
//   попытка — ATTEMPT_MS, сетевая ошибка, 5xx, 429 или 403 — ещё одна через RETRY_DELAY_MS (restore только читает — повтор
//   безопасен; при пуле прокси — через другой адрес и до 3 попыток);
//   BREAKER_FAILS неудач подряд — BREAKER_MS к оригиналу не ходим вовсе, сразу { error: "original" } (а не копить висящие)
const ORIGINAL_PARALLEL = 4, ATTEMPT_MS = 7000, RETRY_DELAY_MS = 500, BREAKER_FAILS = 3, BREAKER_MS = 60000;
let in_flight = 0, fails_in_row = 0, paused_until = 0;

function original_failed(reason) {
	if (++fails_in_row < BREAKER_FAILS || paused_until > Date.now()) return;
	paused_until = Date.now() + BREAKER_MS;
	console.error("[original] " + fails_in_row + " неудач подряд (" + reason + ") — " + BREAKER_MS / 1000 + " с к оригиналу не ходим");
}

// Повтор — через следующий адрес пула (proxy.js, по кругу). Кроме сетевой ошибки и 5xx — ещё 429 и 403: при пуле это скорее
// лимит или блок одного IP, а не ответ про ключ (неверный ключ — 200 и «0»). Пул из нескольких адресов — 3 попытки, один — 2
const retry_status = s => s >= 500 || s === 429 || s === 403;

async function get_original(url) {
	const attempts = proxy.pool_size() > 1 ? 3 : 2;
	for (let attempt = 1; ; attempt++) {
		try {
			const r = await proxy.get_text(url, { timeout: ATTEMPT_MS, limit: 512 * 1024 });
			if (!retry_status(r.status) || attempt >= attempts) return r;
		} catch (e) {
			if (attempt >= attempts) throw e;
		}
		await new Promise(resolve => setTimeout(resolve, RETRY_DELAY_MS));
	}
}

// Профиль у оригинала по ключу: { snap } или { error }:
//   key — оригинал ключ не принял (ответ «0»); original — не ответил / не 200 / не JSON / пауза после сбоев;
//   crowded — уже идёт ORIGINAL_PARALLEL запросов; data — ответ не прошёл проверку
async function fetch_profile(key) {
	if (paused_until > Date.now()) return { error: "original" };
	if (in_flight >= ORIGINAL_PARALLEL) return { error: "crowded" };
	const url = config.ORIGINAL_API + "restore?userid=" + encodeURIComponent(key.i) + "&token=" + encodeURIComponent(key.k);
	let r;
	in_flight++;
	try {
		r = await get_original(url);
	} catch (e) {
		original_failed(e && e.message);
		return { error: "original" };
	} finally {
		in_flight--;
	}
	if (r.status >= 500) { original_failed("HTTP " + r.status); return { error: "original" }; }
	fails_in_row = 0;
	if (r.status !== 200) return { error: "original" };
	if (r.text.trim() === "0") return { error: "key" };
	let data;
	try { data = JSON.parse(r.text); } catch (e) { return { error: "original" }; }
	const snap = validate(data);
	return snap ? { snap } : { error: "data" };
}

module.exports = { parse_key, validate, fetch_profile, SEASON_ARRAYS, COSMETIC_KEYS };
