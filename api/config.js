"use strict";
// Настройки API. Секреты (RESEND_API_KEY, NODE_SECRET, IMPORT_PROXY_URL) — только из переменных окружения, в git не класть:
//   GOOGLE_CLIENT_ID=… RESEND_API_KEY=… MAIL_FROM=… NODE_SECRET=… IMPORT_PROXY_URL=… node server.js
const path = require("path");

const list = (value, fallback) => String(value || fallback).split(",").map(s => s.trim()).filter(Boolean);

// Facebook убран (владелец, 2026-11-27): в LOGIN_METHODS его нет, «facebook» отбрасывается
const LOGIN_KNOWN = ["google", "password"];
const LOGIN_METHODS = list(process.env.LOGIN_METHODS, "google").filter(m => LOGIN_KNOWN.includes(m));

module.exports = {
	PORT: Number(process.env.PORT) || 3002,

	// База — SQLite, встроенный node:sqlite (Node 22.13 и новее, без npm-пакетов)
	DB_FILE: process.env.DB_FILE || path.join(__dirname, "data", "accounts.db"),

	// OAuth-клиент Google, тип Web (Google Auth Platform, «Web client 1»): тот же id — в клиенте, GOOGLE_CLIENT_ID в
	// frontend/utils/account.js. Id не секретный; секрет клиента не нужен (вход — токен-клиент, проверка — tokeninfo)
	GOOGLE_CLIENT_ID: process.env.GOOGLE_CLIENT_ID || "", // here was my secret google key, put your instead YOUR_GOOGLE_CLIENT_ID.apps.googleusercontent.com 

	// Способы входа (владелец, 2026-11-26…27), через запятую: google, password. Клиент показывает только их (GET /config),
	// API принимает только их. Переключить сайт с Google на e-mail + пароль — LOGIN_METHODS=password: аккаунты, импорт и
	// статистика не теряются (аккаунт — свой id, Google — только привязка к нему, таблица logins). Пароль, заданный
	// в профиле заранее, и вход ключом starve_account импортированного аккаунта работают при любом наборе
	LOGIN_METHODS: LOGIN_METHODS.length ? LOGIN_METHODS : ["google"],

	// Письма с кодами (регистрация, сброс пароля, привязка почты) — Resend, HTTP API (mail.js). Нет RESEND_API_KEY — коды не
	// отправляются (API отвечает { error: "mail" }); DEV=1 — код пишется в консоль API (отладка у себя)
	RESEND_API_KEY: process.env.RESEND_API_KEY || "",
	MAIL_FROM: process.env.MAIL_FROM || "",                       // «Starve2 <noreply@starve2.io>» — домен подтверждён в Resend
	DEV: process.env.DEV === "1",
	MAIL_DAILY_LIMIT: Number(process.env.MAIL_DAILY_LIMIT) || 90, // писем в сутки на всё API (бесплатный Resend — 100 в день)

	// API оригинала — для импорта: restore?userid=&token= (проверено владельцем 2026-11-25, с VPS Cloudflare пускает)
	ORIGINAL_API: "https://token.starve.io/",

	// К оригиналу — только через прокси (proxy.js): http://, https://, socks5:// с user:pass@. Не задан — импорт выключен;
	// ALLOW_DIRECT_IMPORT=1 — напрямую с IP этой машины, только для отладки у себя
	IMPORT_PROXY_URL: process.env.IMPORT_PROXY_URL || "",
	ALLOW_DIRECT_IMPORT: process.env.ALLOW_DIRECT_IMPORT === "1",

	// На каком адресе слушать: 127.0.0.1 — снаружи только через nginx (deploy/nginx/frankfurt.conf, api.starve2.io)
	HOST: process.env.HOST || "127.0.0.1",

	// Сайт, с которого браузер ходит в API (CORS, server.js): только он, точно (схема, домен, без слеша в конце).
	// Через запятую, если понадобится ещё (SITE_ORIGINS=https://starve2.io,https://test.starve2.io)
	SITE_ORIGINS: list(process.env.SITE_ORIGINS, "https://starve2.io"),

	// Список серверов (GET /list, servers.js): регионы — имена нод, адрес режима — wss://<регион>.<GAME_DOMAIN>/ws/<режим>
	// (deploy/nginx/frankfurt.conf, atlanta.conf). Игровые серверы раз в 5 с шлют онлайн (POST /node/heartbeat) с секретом
	// NODE_SECRET — тем же, что у них в окружении; не задан — heartbeat не принимается и список пустой
	GAME_REGIONS: list(process.env.GAME_REGIONS, "frankfurt,atlanta"),
	GAME_DOMAIN: process.env.GAME_DOMAIN || "starve2.io",
	NODE_SECRET: process.env.NODE_SECRET || "",
	HEARTBEAT_TTL_MS: 15000,          // нет heartbeat столько — сервера нет в списке

	// Ключ входа живёт столько дней с последнего использования (как starve_account у оригинала — 30 дней)
	SESSION_DAYS: 30,

	// Наш текущий сезон — номер в массиве seasons профиля (у оригинала сейчас последний — 9-й, номер 8)
	// Наш сезон: номер с нуля, 8 — «сезон 9» (владелец, 2026-11-27); 0…7 — сезоны оригинала (results.js, архив досок).
	// Новый сезон — +1: очки и уровень с нуля, хлеб, косметика, наборы остаются
	CURRENT_SEASON: 8,

	// Кто стоит перед API (nginx на этой же машине — loopback): от этого req.ip для лимитов запросов
	TRUST_PROXY: process.env.TRUST_PROXY || "loopback",
};
