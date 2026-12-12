"use strict";
// Запросы наружу (Google, оригинал) и проверка входа (Facebook убран — владелец, 2026-11-27)
const config = require("./config");
const { clean_email } = require("./credentials");

const ID_RE = /^\d{5,32}$/;                 // id пользователя у Google (sub, 21 цифра; он же userid у оригинала)

// GET с таймаутом и пределом размера ответа: читаем потоком и рвём, если больше limit
async function fetch_text(url, { timeout = 8000, limit = 256 * 1024, headers } = {}) {
	const res = await fetch(url, { headers, redirect: "error", signal: AbortSignal.timeout(timeout) });
	if (!res.body) return { status: res.status, text: "" };
	const reader = res.body.getReader();
	const chunks = [];
	let size = 0;
	for (;;) {
		const { done, value } = await reader.read();
		if (done) break;
		size += value.length;
		if (size > limit) {
			await reader.cancel();
			throw new Error("response too large: " + url.split("?")[0]);
		}
		chunks.push(value);
	}
	return { status: res.status, text: Buffer.concat(chunks).toString("utf8") };
}

// JSON-объект из ответа 200, иначе null (и при сетевой ошибке)
async function fetch_json(url, options) {
	try {
		const r = await fetch_text(url, Object.assign({ limit: 64 * 1024 }, options));
		if (r.status !== 200) return null;
		const data = JSON.parse(r.text);
		return data && typeof data === "object" && !Array.isArray(data) ? data : null;
	} catch (e) {
		return null;
	}
}

// Google: токен доступа из кнопки входа (Google Identity Services, токен-клиент) или id_token (JWT).
// Проверяем у Google, что токен живой и выдан НАШЕМУ приложению (aud), — чужой (например, оригинала) не пройдёт.
// Возвращает { id: sub — номер аккаунта Google (у оригинала это и есть userid), email } или null. email — только если
// Google его подтвердил (email_verified), иначе null: по почте потом входят по паролю и сбрасывают его (владелец,
// 2026-11-26 — почту хранить с самого старта; клиент просит scope email)
async function google(token) {
	if (!config.GOOGLE_CLIENT_ID || typeof token !== "string" || !/^[A-Za-z0-9._\-]{20,4096}$/.test(token)) return null;
	const jwt = token.split(".").length === 3;
	const info = await fetch_json("https://oauth2.googleapis.com/tokeninfo?" +
		(jwt ? "id_token=" : "access_token=") + encodeURIComponent(token));
	if (!info || info.aud !== config.GOOGLE_CLIENT_ID) return null;
	if (!(Number(info.exp) * 1000 > Date.now())) return null;
	if (jwt && info.iss !== "accounts.google.com" && info.iss !== "https://accounts.google.com") return null;
	let sub = info.sub, email = info.email, verified = info.email_verified;
	if ((sub === undefined || email === undefined) && !jwt) {
		const me = await fetch_json("https://openidconnect.googleapis.com/v1/userinfo", { headers: { Authorization: "Bearer " + token } });
		if (me && (sub === undefined || String(me.sub) === String(sub))) { sub = me.sub; email = me.email; verified = me.email_verified; }
	}
	sub = String(sub);
	if (!ID_RE.test(sub)) return null;
	return { id: sub, email: String(verified) === "true" ? clean_email(email) : null };
}

module.exports = { fetch_text, fetch_json, google, ID_RE };
