"use strict";
// Пароли, коды на почту и лимиты к ним (владелец, 2026-11-26): вход по e-mail + паролю без Google, привязка почты, сброс
// пароля. Лимиты жёсткие — чтобы не сожгли письма Resend и не перебирали пароли:
//   коды: с одного IP — 5 за 15 мин, на один e-mail — 3 в час и не чаще раза в минуту, всего — MAIL_DAILY_LIMIT в сутки;
//   ввод кода: 5 попыток на код, с одного IP — 30 за 15 мин;
//   пароль: с одного IP — 10 за 15 мин, на один e-mail — 10 в час (и при смене пароля в профиле);
//   вход ключом starve_account: с одного IP — 5 за 15 мин (каждый — запрос к оригиналу).
const crypto = require("crypto");
const config = require("./config");
const mail = require("./mail");

const MIN = 60000;

// Счётчик «не больше max за window мс» на ключ (IP, e-mail); старые ключи чистятся раз в минуту
function limiter(max, window) {
	const hits = new Map();
	setInterval(() => { const now = Date.now(); for (const [k, h] of hits) if (h.reset <= now) hits.delete(k); }, MIN).unref();
	return key => {
		const now = Date.now();
		let h = hits.get(key);
		if (!h || h.reset <= now) hits.set(key, h = { n: 0, reset: now + window });
		return ++h.n <= max;
	};
}

const code_ip = limiter(5, 15 * MIN);
const code_email = limiter(3, 60 * MIN);
const check_ip = limiter(30, 15 * MIN);
const password_ip = limiter(10, 15 * MIN);
const password_email = limiter(10, 60 * MIN);
const original_ip = limiter(5, 15 * MIN);
let daily = { n: 0, reset: 0 };

// E-mail: без пробелов, одна @, домен с точкой; хранится в нижнем регистре. Пароль: 8…128 знаков, любые
const EMAIL_RE = /^[^\s@"<>(),;:\\[\]]{1,64}@[a-z0-9](?:[a-z0-9-]{0,62}[a-z0-9])?(?:\.[a-z0-9](?:[a-z0-9-]{0,62}[a-z0-9])?)+$/;
function clean_email(value) {
	if (typeof value !== "string") return null;
	const email = value.trim().toLowerCase();
	return email.length <= 254 && EMAIL_RE.test(email) ? email : null;
}
// Почта для сравнения (владелец, 2026-11-29: «если почта та же — аккаунт тот же»): у Gmail точки в имени и +метка не
// значат ничего, googlemail.com — тот же gmail.com, — одни и те же ящик и аккаунт Google. Хранится рядом с почтой
// (accounts.email_key), по ней ищут аккаунт; сама почта — как её ввели (на неё и уходят коды). email — уже clean_email
function email_key(email) {
	if (!email) return null;
	const at = email.lastIndexOf("@");
	let local = email.slice(0, at), domain = email.slice(at + 1);
	if (domain === "googlemail.com") domain = "gmail.com";
	if (domain === "gmail.com") local = local.split("+")[0].replace(/\./g, "");
	return local + "@" + domain;
}
function clean_password(value) {
	return typeof value === "string" && value.length >= 8 && value.length <= 128 ? value : null;
}

// scrypt (node:crypto, в пуле потоков — сервер не встаёт): N 2^15, r 8, p 1 — 32 МБ и ~0.1 с на пароль.
// Хранится "scrypt$N$r$p$соль$хеш" (base64url) — параметры можно поднять потом, старые пароли проверятся по своим
const SCRYPT = { N: 32768, r: 8, p: 1 };
const KEYLEN = 32;
function scrypt(password, salt, { N, r, p }) {
	return new Promise((resolve, reject) =>
		crypto.scrypt(password, salt, KEYLEN, { N, r, p, maxmem: 128 * N * r * 2 }, (e, key) => (e ? reject(e) : resolve(key))));
}
async function hash_password(password) {
	const salt = crypto.randomBytes(16);
	const key = await scrypt(password, salt, SCRYPT);
	return ["scrypt", SCRYPT.N, SCRYPT.r, SCRYPT.p, salt.toString("base64url"), key.toString("base64url")].join("$");
}
// Нет пароля (нет аккаунта) — считаем на пустом месте столько же, чтобы по времени ответа не узнать, есть ли такая почта
const DUMMY = "scrypt$32768$8$1$AAAAAAAAAAAAAAAAAAAAAA$" + Buffer.alloc(KEYLEN).toString("base64url");
async function verify_password(password, stored) {
	const parts = String(stored || DUMMY).split("$");
	if (parts.length !== 6 || parts[0] !== "scrypt") return false;
	const [N, r, p] = parts.slice(1, 4).map(Number);
	if (![N, r, p].every(Number.isSafeInteger) || N > 1 << 20 || r > 32 || p > 16) return false;
	const want = Buffer.from(parts[5], "base64url");
	const got = await scrypt(String(password), Buffer.from(parts[4], "base64url"), { N, r, p });
	return !!stored && want.length === got.length && crypto.timingSafeEqual(want, got);
}

// Коды: 6 цифр, 15 мин, 5 попыток; в памяти (перезапуск API — запросить снова). Ключ — назначение + e-mail; код привязан
// к аккаунту, для которого выдан (link / reset), — чужим аккаунтом его не применить
const CODE_TTL = 15 * MIN;
const CODE_TRIES = 5;
const codes = new Map();
setInterval(() => { const now = Date.now(); for (const [k, c] of codes) if (c.until <= now) codes.delete(k); }, MIN).unref();
const code_hash = (email, code) => crypto.createHash("sha256").update(email + "\n" + code).digest();

// Можно ли сейчас слать код на этот e-mail с этого IP (и засчитать попытку). Проверять до того, как смотреть, есть ли
// аккаунт: так по лимиту не узнать, существует ли почта
// Лимиты на почту — по email_key: варианты Gmail с точками — один ящик, ими лимит не обойти
function code_allowed(ip, email) {
	const c = codes.get("cooldown:" + email_key(email));
	if (c && c.until > Date.now()) return false;
	return code_ip(ip) && code_email(email_key(email));
}

// Отправить код: { ok: 1 } или { error: "mail" } (почта выключена или Resend не принял) / { error: "rate" } (суточный предел)
async function send_code(purpose, email, account) {
	if (!mail.enabled()) return { error: "mail" };
	const now = Date.now();
	if (daily.reset <= now) daily = { n: 0, reset: now + 24 * 60 * MIN };
	if (++daily.n > config.MAIL_DAILY_LIMIT) {
		if (daily.n === config.MAIL_DAILY_LIMIT + 1) console.error("[mail] суточный предел писем:", config.MAIL_DAILY_LIMIT);
		return { error: "rate" };
	}
	const code = String(crypto.randomInt(0, 1000000)).padStart(6, "0");
	const key = purpose + ":" + email;
	codes.set(key, { hash: code_hash(email, code), account: account || 0, until: now + CODE_TTL, tries: 0 });
	codes.set("cooldown:" + email_key(email), { until: now + MIN });
	if (await mail.send_code(email, code, purpose)) return { ok: 1 };
	codes.delete(key);
	return { error: "mail" };
}

// Код верный (и выдан этому аккаунту) — true, код больше не действует. Неверный — попытка засчитана
function check_code(purpose, email, code, account, ip) {
	if (!check_ip(ip) || typeof code !== "string" || !/^\d{6}$/.test(code)) return false;
	const key = purpose + ":" + email;
	const c = codes.get(key);
	if (!c || c.until <= Date.now() || c.account !== (account || 0)) return false;
	if (++c.tries > CODE_TRIES) { codes.delete(key); return false; }
	if (!crypto.timingSafeEqual(c.hash, code_hash(email, code))) return false;
	codes.delete(key);
	return true;
}

const password_allowed = (ip, email) => password_ip(ip) && password_email(email_key(email));
const original_allowed = ip => original_ip(ip);

module.exports = {
	clean_email, email_key, clean_password, hash_password, verify_password,
	code_allowed, send_code, check_code, password_allowed, original_allowed,
};
