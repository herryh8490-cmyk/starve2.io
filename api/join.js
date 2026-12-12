"use strict";
// Токен захода в игру (антибот, Roadmap, этап 2, п. 4; аккаунт в игре — владелец, 2026-11-27). Клиент перед каждым
// подключением к игровому серверу берёт его здесь (POST /join) и кладёт в адрес WebSocket (?t=). Игровой сервер проверяет
// его сам, в памяти, без запросов к API: подпись, срок, IP, одноразовость (server.cpp: join_token_ok) — и берёт из него
// аккаунт, уровень, набор за хлеб и проверенную косметику (shop.game_profile), а не то, что прислал клиент в handshake.
//
// Формат: <срок, unix с>.<nonce: 12 знаков base64url>.<данные>.<подпись: 43 знака base64url>
//   данные  = аккаунт_уровень_набор_скин_аксессуар_рюкзак_книга_ящик_ящик-смерти — целые через "_" (гость: аккаунт 0)
//   подпись = HMAC-SHA256(ключ, "j2|<срок>|<nonce>|<данные>|<ip>")
//   ключ    = HMAC-SHA256(NODE_SECRET, "starve2-join-v1") — свой ключ из общего секрета, а не сам секрет heartbeat
//   ip      = "4:a.b.c.d" или "6:<первые 64 бита адреса, 16 знаков hex>": у IPv6 адрес внутри /64 меняется (временные адреса)
// Тот же код — в server.cpp (join_ip_key, join_token_ok): правишь здесь — правь и там.
const crypto = require("crypto");
const net = require("net");
const config = require("./config");
const accounts = require("./accounts");
const shop = require("./shop");

const TTL_S = 60;   // токен живёт минуту: клиент берёт его прямо перед подключением
const KEY = config.NODE_SECRET ? crypto.createHmac("sha256", config.NODE_SECRET).update("starve2-join-v1").digest() : null;

// IP — в подпись (как join_ip_key в server.cpp). IPv4 в IPv6 (::ffff:1.2.3.4) — как IPv4. Не IP — ""
function ip_key(value) {
	let ip = String(value || "").trim();
	if (/^::ffff:/i.test(ip) && net.isIPv4(ip.slice(7))) ip = ip.slice(7);
	if (net.isIPv4(ip)) return "4:" + ip;
	if (!net.isIPv6(ip) || ip.includes("%")) return "";
	const halves = ip.split("::");
	const part = s => (s ? s.split(":") : []);
	const head = part(halves[0]), tail = halves.length > 1 ? part(halves[1]) : [];
	const last = halves.length > 1 ? tail : head;
	if (last.length && last[last.length - 1].includes(".")) {   // хвост IPv4: ::ffff:1.2.3.4, 64:ff9b::1.2.3.4
		const v4 = last.pop().split(".").map(Number);
		last.push(((v4[0] << 8) | v4[1]).toString(16), ((v4[2] << 8) | v4[3]).toString(16));
	}
	const groups = halves.length > 1 ? head.concat(new Array(8 - head.length - tail.length).fill("0"), tail) : head;
	if (groups.length !== 8) return "";
	const words = groups.map(g => parseInt(g, 16));
	if (words.slice(0, 5).every(w => w === 0) && words[5] === 0xffff)
		return "4:" + [words[6] >> 8, words[6] & 255, words[7] >> 8, words[7] & 255].join(".");
	return "6:" + words.slice(0, 4).map(w => w.toString(16).padStart(4, "0")).join("");
}

function signature(exp, nonce, data, ipk) {
	return crypto.createHmac("sha256", KEY).update("j2|" + exp + "|" + nonce + "|" + data + "|" + ipk).digest("base64url");
}

// Данные токена — порядок полей как в server.cpp (JoinInfo)
function token_data(p) {
	return [p.account, p.level, p.kit, p.skin, p.accessory, p.bag, p.book, p.crate, p.dead].join("_");
}

// Проверка, что заходит человек, — точка расширения (владелец: позже, может быть, Cloudflare Turnstile). Сейчас пускает всех.
// Turnstile: клиент кладёт в тело /join { turnstile: <ответ виджета> }, здесь — POST
// https://challenges.cloudflare.com/turnstile/v0/siteverify { secret: TURNSTILE_SECRET, response, remoteip: req.ip },
// success: false → { ok: false, error: "human" }. server.cpp при этом не меняется: он проверяет только подпись токена
async function human_check(req, body) {   // eslint-disable-line no-unused-vars
	return { ok: true };
}

// POST /join { userid?, key?, skin, accessory, bag, book, crate, dead } → { t: токен, e: срок } или { error }. Ключ входа
// не подошёл или его нет — заходит гостем (аккаунт 0, только бесплатная косметика). Нет NODE_SECRET — токенов нет
// ({ error: "join" }): игровой сервер без NODE_SECRET их и не спрашивает (отладка у себя)
async function issue(req, body) {
	if (!KEY) return { error: "join" };
	const check = await human_check(req, body);
	if (!check || !check.ok) return { error: (check && check.error) || "human" };
	const ipk = ip_key(req.ip);
	if (!ipk) return { error: "ip" };
	const acc = body.userid !== undefined && body.key !== undefined ? accounts.check_session(body.userid, body.key) : null;
	const data = token_data(shop.game_profile(acc, body));
	const exp = Math.floor(Date.now() / 1000) + TTL_S;
	const nonce = crypto.randomBytes(9).toString("base64url");
	return { t: exp + "." + nonce + "." + data + "." + signature(exp, nonce, data, ipk), e: exp };
}

// Та же проверка, что в server.cpp (без одноразовости) — для тестов: данные токена (массив чисел) или null
function verify(token, ip, now_s) {
	const m = /^(\d{1,12})\.([A-Za-z0-9_-]{12})\.(\d{1,10}(?:_\d{1,10}){8})\.([A-Za-z0-9_-]{43})$/.exec(String(token || ""));
	if (!m || !KEY) return null;
	const exp = Number(m[1]);
	if (exp + 5 < now_s || exp > now_s + 120) return null;
	const ipk = ip_key(ip);
	if (!ipk) return null;
	const want = Buffer.from(signature(m[1], m[2], m[3], ipk)), got = Buffer.from(m[4]);
	if (want.length !== got.length || !crypto.timingSafeEqual(want, got)) return null;
	return m[3].split("_").map(Number);
}

module.exports = { issue, verify, ip_key, token_data, enabled: () => !!KEY, TTL_S };
