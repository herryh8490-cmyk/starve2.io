"use strict";
// API аккаунтов (Node 22.13+): node server.js — переменные окружения в config.js.
// Вход и импорт (владелец, 2026-11-25…27): Google со своим id приложения (Facebook убран), e-mail + пароль (LOGIN_METHODS),
// вход ключом starve_account импортированного аккаунта; профиль — в формате ответа login у оригинала; импорт с оригинала —
// один раз, по строке starve_account (original.js). Список серверов — GET /list (servers.js).
const express = require("express");
const cors = require("cors");
const config = require("./config");
const verify = require("./verify");
const accounts = require("./accounts");
const credentials = require("./credentials");
const mail = require("./mail");
const servers = require("./servers");
const proxy = require("./proxy");
const join = require("./join");
const shop = require("./shop");
const results = require("./results");

const app = express();
app.set("trust proxy", config.TRUST_PROXY);
app.disable("x-powered-by");

// CORS: сайт (https://starve2.io) и API (https://api.starve2.io) — разные origin. Пускаем только сайт (config.SITE_ORIGINS), с
// credentials: до релиза браузер должен нести на api.starve2.io куку s2pass (правило WAF Cloudflare, deploy/README.md), а
// у запроса с другого origin куки уходят, только если клиент просит (withCredentials) и API отвечает Allow-Credentials.
// Ключ входа — по-прежнему в теле запроса, своих кук у API нет. http://localhost:<порт> — только когда сам запрос пришёл
// на localhost (отладка у себя: клиент localhost:8080 → API localhost:3002); через nginx Host всегда api.starve2.io.
const LOCAL_ORIGIN = /^http:\/\/(localhost|127\.0\.0\.1)(:\d{1,5})?$/;
const local_request = req => req.hostname === "localhost" || req.hostname === "127.0.0.1";
app.use(cors((req, done) => {
	const origin = req.header("Origin");
	const ok = !!origin && (config.SITE_ORIGINS.includes(origin) || (local_request(req) && LOCAL_ORIGIN.test(origin)));
	done(null, { origin: ok ? origin : false, credentials: true, methods: ["GET", "POST"], allowedHeaders: ["Content-Type"], maxAge: 600 });
}));
app.use(express.json({ limit: "8kb" }));

// Лимит запросов с одного IP: не больше max за минуту (грубый, на всё; у кодов и паролей — свои, credentials.js)
function limit(max) {
	const hits = new Map();
	setInterval(() => hits.clear(), 60000).unref();
	return (req, res, next) => {
		const n = (hits.get(req.ip) || 0) + 1;
		hits.set(req.ip, n);
		if (n > max) return res.status(429).json({ error: "rate" });
		next();
	};
}

const body = (req) => (req.body && typeof req.body === "object" ? req.body : {});
const method_on = name => config.LOGIN_METHODS.includes(name);
const session = req => accounts.check_session(body(req).userid, body(req).key);
const logged = (res, r) => res.json(Object.assign(accounts.profile(r.acc), { key: r.key }));   // профиль + новый ключ входа

// Что показывать на сайте: способы входа (LOGIN_METHODS) и работает ли почта (коды)
app.get("/config", limit(60), (req, res) => {
	res.json({ login: config.LOGIN_METHODS, mail: mail.enabled() ? 1 : 0 });
});

// Вход Google: { type: 0, token } → профиль + key (ключ входа, хранится у клиента) или { error: "login" }; вход Google
// выключен (LOGIN_METHODS) или другой type (1 — был Facebook, убран; владелец, 2026-11-27) — { error: "method" }
app.post("/login", limit(20), async (req, res) => {
	const { type, token } = body(req);
	if (type !== 0 || !method_on("google")) return res.json({ error: "method" });
	const g = await verify.google(token);
	if (!g) return res.json({ error: "login" });
	logged(res, accounts.login(0, g.id, g.email));
});

// Вход по e-mail и паролю: { email, password } → профиль + key или { error: "password" | "rate" }.
// Работает при любом LOGIN_METHODS: пароль могли задать в профиле заранее
app.post("/login/password", limit(30), async (req, res) => {
	const email = credentials.clean_email(body(req).email), password = body(req).password;
	if (!email || typeof password !== "string" || password.length > 128) return res.json({ error: "password" });
	if (!credentials.password_allowed(req.ip, email)) return res.json({ error: "rate" });
	const r = await accounts.login_password(email, password);
	if (!r) return res.json({ error: "password" });
	logged(res, r);
});

// Регистрация, шаг 1: { email } → код на почту. { ok } или { error: method | email | rate | exists | mail }
// Регистрация на почту, которая уже у аккаунта без пароля (входили только через Google), — задаёт пароль этому аккаунту
// (владелец, 2026-11-27: «в разы удобнее», без отдельного флага в базе). Доступ к почте подтверждает код, как при сбросе
// пароля. Аккаунт с паролем — «exists» (войти или сбросить). { id: 0 } — новый аккаунт, { id } — без пароля, null — занята.
// Код привязан к этому id (credentials.check_code): код для нового аккаунта к существующему не подойдёт, и наоборот
function register_target(email) {
	const acc = accounts.by_email(email);
	if (!acc) return { id: 0 };
	if (acc.password_hash || !acc.email_verified) return null;
	return { id: acc.id };
}

app.post("/register/code", limit(20), async (req, res) => {
	if (!method_on("password")) return res.json({ error: "method" });
	const email = credentials.clean_email(body(req).email);
	if (!email) return res.json({ error: "email" });
	if (!mail.enabled()) return res.json({ error: "mail" });
	if (!credentials.code_allowed(req.ip, email)) return res.json({ error: "rate" });
	const target = register_target(email);
	if (!target) return res.json({ error: "exists" });
	res.json(await credentials.send_code("register", email, target.id));
});

// Регистрация, шаг 2: { email, code, password } → профиль + key или { error: method | email | weak | code | exists }
app.post("/register", limit(20), async (req, res) => {
	if (!method_on("password")) return res.json({ error: "method" });
	const email = credentials.clean_email(body(req).email);
	const password = credentials.clean_password(body(req).password);
	if (!email) return res.json({ error: "email" });
	if (!password) return res.json({ error: "weak" });
	const target = register_target(email);
	if (!target) return res.json({ error: "exists" });
	if (!credentials.check_code("register", email, body(req).code, target.id, req.ip)) return res.json({ error: "code" });
	if (target.id) {   // аккаунт без пароля: пароль ему, остальные ключи входа сбрасываются (как при сбросе пароля)
		const key = accounts.set_password(target.id, await credentials.hash_password(password), null);
		console.log("[register] password for existing account", target.id);
		return logged(res, { acc: accounts.get(target.id), key });
	}
	const r = accounts.register(email, await credentials.hash_password(password));
	if (r.error) return res.json(r);
	console.log("[register] account", r.acc.id);
	logged(res, r);
});

// Забыл пароль: { email } → код на почту, если у этой почты есть аккаунт. Ответ одинаковый — есть такой аккаунт или нет
// ({ ok }), кроме { error: email | rate | mail }
app.post("/password/forgot", limit(20), async (req, res) => {
	const email = credentials.clean_email(body(req).email);
	if (!email) return res.json({ error: "email" });
	if (!mail.enabled()) return res.json({ error: "mail" });
	if (!credentials.code_allowed(req.ip, email)) return res.json({ error: "rate" });
	const acc = accounts.by_email(email);
	if (!acc || !acc.email_verified) return res.json({ ok: 1 });
	res.json(await credentials.send_code("reset", email, acc.id));
});

// Новый пароль по коду: { email, code, password } → профиль + key (все прежние ключи входа больше не действуют) или
// { error: email | weak | code }
app.post("/password/reset", limit(20), async (req, res) => {
	const email = credentials.clean_email(body(req).email);
	const password = credentials.clean_password(body(req).password);
	if (!email) return res.json({ error: "email" });
	if (!password) return res.json({ error: "weak" });
	const acc = accounts.by_email(email);
	if (!acc || !credentials.check_code("reset", email, body(req).code, acc.id, req.ip)) return res.json({ error: "code" });
	const key = accounts.set_password(acc.id, await credentials.hash_password(password), null);
	console.log("[password] reset, account", acc.id);
	logged(res, { acc: accounts.get(acc.id), key });
});

// Профиль, привязать почту, шаг 1: { userid, key, email } → код на неё. { ok } или { error: session | done | email | rate |
// exists | mail }. Почта уже есть — done (сменить почту — отложено, владелец, 2026-11-26)
app.post("/email/code", limit(20), async (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	if (acc.email && acc.email_verified) return res.json({ error: "done" });
	const email = credentials.clean_email(body(req).email);
	if (!email) return res.json({ error: "email" });
	if (!mail.enabled()) return res.json({ error: "mail" });
	if (!credentials.code_allowed(req.ip, email)) return res.json({ error: "rate" });
	if (accounts.by_email(email)) return res.json({ error: "exists" });
	res.json(await credentials.send_code("link", email, acc.id));
});

// Профиль, привязать почту, шаг 2: { userid, key, email, code } → профиль или { error: session | done | email | code | exists }
app.post("/email/confirm", limit(20), (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	if (acc.email && acc.email_verified) return res.json({ error: "done" });
	const email = credentials.clean_email(body(req).email);
	if (!email) return res.json({ error: "email" });
	if (!credentials.check_code("link", email, body(req).code, acc.id, req.ip)) return res.json({ error: "code" });
	if (!accounts.set_email(acc.id, email)) return res.json({ error: "exists" });
	res.json(accounts.profile(accounts.get(acc.id)));
});

// Профиль, задать или сменить пароль (запасной вход на случай, если Google выключат): { userid, key, password, old } →
// профиль или { error: session | email | weak | password | rate }. Нужна подтверждённая почта — по ней вход. Пароль уже
// был — нужен старый (old); при смене остальные устройства выходят
app.post("/password/set", limit(20), async (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	if (!acc.email || !acc.email_verified) return res.json({ error: "email" });
	const password = credentials.clean_password(body(req).password);
	if (!password) return res.json({ error: "weak" });
	if (acc.password_hash) {
		if (!credentials.password_allowed(req.ip, acc.email)) return res.json({ error: "rate" });
		if (!(await credentials.verify_password(body(req).old, acc.password_hash))) return res.json({ error: "password" });
	}
	accounts.set_password(acc.id, await credentials.hash_password(password), acc.password_hash ? body(req).key : undefined);
	console.log("[password]", acc.password_hash ? "changed" : "set", "account", acc.id);
	res.json(accounts.profile(accounts.get(acc.id)));
});

// Вход ключом starve_account (аккаунт оригинала уже импортирован к нам): { account } → профиль + key или { error }
// (accounts.login_original). При любом LOGIN_METHODS: запасной путь, если Google выключат, а пароля нет
app.post("/login/original", limit(10), async (req, res) => {
	if (!credentials.original_allowed(req.ip)) return res.json({ error: "rate" });
	const r = await accounts.login_original(body(req).account);
	if (r.error) return res.json(r);
	logged(res, r);
});

// Повторный вход по ключу: { userid, key } → профиль или { error: "session" }
app.post("/restore", limit(60), (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	res.json(accounts.profile(acc));
});

app.post("/logout", limit(60), (req, res) => {
	accounts.logout(body(req).userid, body(req).key);
	res.json({ ok: 1 });
});

// Импорт с оригинала: { userid, key, account: строка starve_account } → профиль или { error } (accounts.do_import)
app.post("/import", limit(10), async (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	const r = await accounts.do_import(acc, body(req).account);
	if (r.error) return res.json(r);
	res.json(accounts.profile(accounts.get(acc.id)));
});

// Список серверов с живым онлайном (servers.js); кеш — секунда
app.get("/list", limit(120), (req, res) => {
	res.set("Cache-Control", "no-store").type("json").send(servers.list_json());
});

// Игровой сервер: онлайн раз в 5 с. Authorization: Bearer <NODE_SECRET>; { region, mode, online, max } → { ok } или 401 / { error }
app.post("/node/heartbeat", limit(600), (req, res) => {
	if (!servers.node_authorized(req.header("Authorization"))) return res.status(401).json({ error: "secret" });
	res.json(servers.heartbeat(body(req)));
});

// После смерти клиент спрашивает хлеб и очки (как у оригинала: { b: весь хлеб, s: очки текущего сезона })
app.get("/getBreadAndScore", limit(60), (req, res) => {
	const acc = accounts.get(Number(req.query.userid));
	if (!acc) return res.send("0");
	const p = accounts.profile(acc);
	res.json({ b: p.bread, s: p.seasons[p.seasons.length - 1].score });
});

// Токен захода в игру (join.js; Roadmap, этап 2, п. 4): клиент берёт его перед каждым подключением к игровому серверу,
// тот проверяет подпись сам. { } (позже — ответ Turnstile, join.human_check) → { t, e } или { error }. IP — req.ip (nginx:
// X-Forwarded-For = IP игрока из CF-Connecting-IP). Лимит по IP: 30 в минуту (клиент берёт по одному на попытку захода,
// до 4 попыток подряд); у nginx — свой, общий с входом (deploy/nginx/frankfurt.conf). /token с заглушками dev_* — убран (п. 3)
app.post("/join", limit(30), async (req, res) => {
	res.set("Cache-Control", "no-store").json(await join.issue(req, body(req)));
});

// Магазин за золотой хлеб (shop.js; владелец, 2026-11-27). У старого клиента это были GET с ключом в адресе (buySpin?token=…)
// — у нас POST с ключом в теле, как остальной API (в логи nginx ключ не попадает)
// Спин: { userid, key, spin: 0…5 } → { rand, type, id, bread } или { error: "session" | "spin" | "bread" }
app.post("/buySpin", limit(30), (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	res.json(shop.buy_spin(acc, body(req).spin));
});

// Смена ника (shop.js): { userid, key, name } → { name: base64, firstName: 1, bread, price } или { error: "session" | "name" |
// "bread" }. Первая — бесплатно, дальше 300 хлеба (владелец, 2026-11-27). У старого клиента был GET changeNickname?token=…
app.post("/changeNickname", limit(20), (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	res.json(shop.change_name(acc, body(req).name));
});

// Набор за хлеб (рюкзак и книга при появлении): { userid, key, kit: 0 | 1 } → { kit: мс до конца, bread } или { error }
app.post("/buyKit", limit(20), (req, res) => {
	const acc = session(req);
	if (!acc) return res.json({ error: "session" });
	res.json(shop.buy_kit(acc, body(req).kit));
});

// Итоги жизни с игровых серверов (results.js; Roadmap, этап 2, п. 8): Authorization: Bearer <NODE_SECRET>;
// { results: [...] } → { ok, dup, bad } или 401. Повтор доставки (тот же run) ничего не начисляет
app.post("/node/results", limit(600), (req, res) => {
	if (!servers.node_authorized(req.header("Authorization"))) return res.status(401).json({ error: "secret" });
	res.json(results.submit(body(req)));
});

// Лидерборд (results.js): прошлые сезоны (1–8) — доски оригинала (original_boards/), текущий — свои; строки
// [0, имя, режим, очки, дни, убийства, очки сезона, id], до 1000; кеш 10 с
app.get("/leaderboard", limit(60), (req, res) => {
	res.set("Cache-Control", "no-store").type("json").send(results.leaderboard(req.query));
});

// Кривой JSON в теле — { error: "format" }; остальное — в лог
app.use((err, req, res, next) => {
	if (err && err.status >= 400 && err.status < 500) return res.status(err.status).json({ error: "format" });
	console.error("[api]", req.method, req.path, err);
	res.status(500).json({ error: "server" });
});

app.listen(config.PORT, config.HOST, () => {
	console.log(`[V] Express API запущен на http://${config.HOST}:${config.PORT}`);
	console.log((proxy.can_fetch() ? "[V] " : "[!] ") + proxy.status());
	console.log("[V] вход:", config.LOGIN_METHODS.join(", "));
	if (config.RESEND_API_KEY && config.MAIL_FROM) console.log("[V] коды на почту — Resend, от", config.MAIL_FROM);
	else console.log(config.DEV ? "[!] RESEND_API_KEY / MAIL_FROM не заданы — DEV: коды пишутся сюда, в консоль"
		: "[!] RESEND_API_KEY / MAIL_FROM не заданы — коды на почту не отправляются (регистрация и сброс пароля не работают)");
	if (!servers.enabled()) console.log("[!] NODE_SECRET не задан — heartbeat игровых серверов не принимается, /list пустой");
	console.log(join.enabled() ? "[+] Токены захода (/join): HMAC-SHA256 из NODE_SECRET, " + join.TTL_S + " с"
		: "[!] NODE_SECRET не задан — токенов захода нет (игровой сервер без NODE_SECRET их и не ждёт)");
	if (!config.GOOGLE_CLIENT_ID) console.log("[!] GOOGLE_CLIENT_ID не задан — вход через Google не работает");
});
