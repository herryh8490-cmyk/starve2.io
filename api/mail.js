"use strict";
// Письма с кодами — Resend, HTTP API (владелец, 2026-11-26): обычный fetch, без пакетов. RESEND_API_KEY и MAIL_FROM — из
// окружения (config.js). Ключа нет: с DEV=1 код пишется в консоль API, иначе отправка выключена (enabled() — false).
// Письмо уходит с серверов Resend, не с наших: в заголовках письма IP API нет.
const config = require("./config");

const SITE = (() => { try { return new URL(config.SITE_ORIGINS[0]).host; } catch (e) { return "starve2.io"; } })();

const PURPOSE = {
	register: "finish the sign-up",   // и новый аккаунт, и пароль аккаунту без пароля (server.js, register_target)
	reset: "set a new password",
	link: "add this e-mail to your account",
};

function enabled() {
	return !!(config.RESEND_API_KEY && config.MAIL_FROM) || config.DEV;
}

// Код на почту: true — отправлено (или выведено в консоль в DEV), false — нет
async function send_code(email, code, purpose) {
	const what = PURPOSE[purpose] || "log in";
	const subject = "Your " + SITE + " code: " + code;
	const text = "Your code: " + code + "\n\nEnter it on " + SITE + " to " + what + ". The code works for 15 minutes.\n\n" +
		"If you did not ask for it, ignore this e-mail: nothing changes without the code.";
	const html = "<p>Your code:</p><p style=\"font-size:28px;font-weight:bold;letter-spacing:4px\">" + code + "</p>" +
		"<p>Enter it on " + SITE + " to " + what + ". The code works for 15 minutes.</p>" +
		"<p style=\"color:#777\">If you did not ask for it, ignore this e-mail: nothing changes without the code.</p>";

	if (!config.RESEND_API_KEY || !config.MAIL_FROM) {
		if (!config.DEV) return false;
		console.log("[mail:dev]", email, purpose, code);
		return true;
	}
	try {
		const res = await fetch("https://api.resend.com/emails", {
			method: "POST",
			headers: { Authorization: "Bearer " + config.RESEND_API_KEY, "Content-Type": "application/json" },
			body: JSON.stringify({ from: config.MAIL_FROM, to: [email], subject, text, html }),
			redirect: "error",
			signal: AbortSignal.timeout(10000),
		});
		if (res.ok) return true;
		console.error("[mail] Resend", res.status, (await res.text()).slice(0, 300));
	} catch (e) {
		console.error("[mail] Resend:", e && e.message);
	}
	return false;
}

module.exports = { enabled, send_code };
