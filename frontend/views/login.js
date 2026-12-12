/* Окно входа по e-mail и паролю (наше: у оригинала только Google и Facebook; у нас Facebook убран — владелец, 2026-11-27). Владелец, 2026-11-26: вход можно в любой
 * момент переключить с Google на e-mail + пароль (API, LOGIN_METHODS). Открывается вместо канвас-окна входа, когда пароль
 * включён (ui.open_login); Google — кнопкой здесь же, если включён. Шаги: вход, регистрация (код на почту),
 * сброс пароля (код на почту), вход ключом starve_account (аккаунт оригинала уже импортирован сюда). Рамка и палитра —
 * окна профиля (css/profile_style.css). У первого шага заголовка нет (владелец, 2026-11-27: «и так понятно»). Тексты — на языке игры (options.lang: "ru" / "en"; владелец, 2026-11-27: по-русски
 * для русских), таблица TEXT по ключам data-t; русский — шрифтом с кириллицей (класс sp-ru, как в профиле). */
(function (global) {
	"use strict";
	var TEXT = {
		en: {
			dialog: "Log in", close: "Close", or: "or with e-mail",
			title_login: "", title_register: "CREATE ACCOUNT", title_forgot: "NEW PASSWORD", title_original: "STARVE.IO ACCOUNT",
			email: "E-mail", password: "Password", log_in: "LOG IN", go_forgot: "Forgot the password?", go_register: "Create an account",
			go_original: "Log in with your imported Starve.io account",
			send_code: "SEND CODE", code: "Code from the e-mail", new_password: "Password (8 or more characters)", back: "Back",
			create: "CREATE ACCOUNT", account_email: "E-mail of your account", reset_password: "New password (8 or more characters)",
			save_login: "SAVE AND LOG IN",
			// Шаги списком на тёмной подложке (.sl-note): на дереве сплошной абзац не читался (владелец, 2026-11-27)
			original_note: "<p>Moved your Starve.io account here before? Log in through it:</p><ol><li>Open <b>starve.io</b> and log in there.</li><li>Press <b>F12</b>, open the <b>Console</b> tab, type <code>copy(localStorage.starve_account)</code> and press <b>Enter</b>. The console answers <code>undefined</code>: that is fine, the text is copied.</li><li>Paste it below and press <b>LOG IN</b>.</li></ol><p class=\"sl-tip\">Easier with the transfer bookmark: click it on starve.io and the text fills in by itself.</p>",
			original_area: "Starve.io account text",
			need_login: "Enter your e-mail and password.", need_code: "Press SEND CODE and enter the code from the e-mail.",
			need_text: "Paste the text from starve.io first.", need_email: "Enter your e-mail first.",
			filled: "The text from starve.io is filled in. Press LOG IN."
		},
		ru: {
			dialog: "Вход", close: "Закрыть", or: "или по почте",
			title_login: "", title_register: "НОВЫЙ АККАУНТ", title_forgot: "НОВЫЙ ПАРОЛЬ", title_original: "АККАУНТ STARVE.IO",
			email: "Почта", password: "Пароль", log_in: "ВОЙТИ", go_forgot: "Забыли пароль?", go_register: "Создать аккаунт",
			go_original: "Войти перенесённым аккаунтом Starve.io",
			send_code: "ОТПРАВИТЬ КОД", code: "Код из письма", new_password: "Пароль (от 8 символов)", back: "Назад",
			create: "СОЗДАТЬ АККАУНТ", account_email: "Почта вашего аккаунта", reset_password: "Новый пароль (от 8 символов)",
			save_login: "СОХРАНИТЬ И ВОЙТИ",
			original_note: "<p>Уже переносили сюда аккаунт Starve.io? Войти можно через него:</p><ol><li>Откройте <b>starve.io</b> и войдите там в аккаунт.</li><li>Нажмите <b>F12</b>, откройте вкладку <b>Console</b>, введите <code>copy(localStorage.starve_account)</code> и нажмите <b>Enter</b>. Консоль ответит <code>undefined</code> — так и должно быть, текст скопирован.</li><li>Вставьте его ниже и нажмите <b>ВОЙТИ</b>.</li></ol><p class=\"sl-tip\">Проще с закладкой переноса: на starve.io нажмите на неё, и текст подставится сам.</p>",
			original_area: "Текст аккаунта Starve.io",
			need_login: "Введите почту и пароль.", need_code: "Нажмите ОТПРАВИТЬ КОД и введите код из письма.",
			need_text: "Сначала вставьте текст со starve.io.", need_email: "Сначала введите почту.",
			filled: "Текст со starve.io подставлен. Нажмите ВОЙТИ."
		}
	};
	function create(root, options) {
		options = options || {};
		root.classList.add("starve-profile", "starve-login");
		root.hidden = true;
		root.setAttribute("role", "dialog");
		root.tabIndex = -1;
		// Подпись поля — <span data-t>, поле — отдельно: подпись меняется с языком, поле и его значение не трогаются
		function input(field, label, type, extra) {
			return '<label class="sl-field"><span data-t="' + label + '"></span><input type="' + type + '" data-field="' + field + '" spellcheck="false" ' + (extra || "") + '></label>';
		}
		var EMAIL = 'maxlength="254" autocomplete="email"', CODE = 'maxlength="6" inputmode="numeric" autocomplete="one-time-code"';
		root.innerHTML = '<div class="sl-shell" data-field="shell">' +
			'<div class="lg-head"><h2 data-field="title"></h2><button type="button" class="lg-close" data-action="close" data-field="close"></button></div>' +
			// Кнопка Google — картинка оригинала «LOGIN with Google» (login-google-*.png), без перевода (владелец, 2026-11-27)
			'<div class="sl-providers" data-field="providers"><button type="button" class="sl-google" data-action="google" data-field="google" aria-label="LOGIN with Google"></button>' +
			'<div class="sl-or"><span data-t="or"></span></div></div>' +
			'<form class="sl-step" data-step="login" novalidate>' + input("login-email", "email", "email", 'maxlength="254" autocomplete="username"') + input("login-password", "password", "password", 'maxlength="128" autocomplete="current-password"') +
			'<div class="sl-actions"><button type="submit" class="sp-text-button" data-t="log_in"></button></div>' +
			'<div class="sl-links"><button type="button" class="sl-link" data-go="forgot" data-field="go-forgot" data-t="go_forgot"></button><button type="button" class="sl-link" data-go="register" data-field="go-register" data-t="go_register"></button><button type="button" class="sl-link" data-go="original" data-t="go_original"></button></div></form>' +
			'<form class="sl-step" data-step="register" novalidate hidden>' + input("register-email", "email", "email", EMAIL) +
			'<div class="sl-actions"><button type="button" class="sp-text-button" data-action="register-code" data-t="send_code"></button></div>' +
			input("register-code", "code", "text", CODE) + input("register-password", "new_password", "password", 'maxlength="128" autocomplete="new-password"') +
			'<div class="sl-actions"><button type="button" class="sl-link" data-go="login" data-t="back"></button><button type="submit" class="sp-text-button" data-t="create"></button></div></form>' +
			'<form class="sl-step" data-step="forgot" novalidate hidden>' + input("forgot-email", "account_email", "email", EMAIL) +
			'<div class="sl-actions"><button type="button" class="sp-text-button" data-action="forgot-code" data-t="send_code"></button></div>' +
			input("forgot-code", "code", "text", CODE) + input("forgot-password", "reset_password", "password", 'maxlength="128" autocomplete="new-password"') +
			'<div class="sl-actions"><button type="button" class="sl-link" data-go="login" data-t="back"></button><button type="submit" class="sp-text-button" data-t="save_login"></button></div></form>' +
			'<form class="sl-step" data-step="original" novalidate hidden><div class="sl-note" data-t="original_note"></div>' +
			'<textarea data-field="original-text" rows="3" spellcheck="false" autocomplete="off"></textarea>' +
			'<div class="sl-actions"><button type="button" class="sl-link" data-go="login" data-t="back"></button><button type="submit" class="sp-text-button" data-t="log_in"></button></div></form>' +
			'<p class="sp-status" data-field="status" role="status" aria-live="polite"></p></div>';
		function field(name) { return root.querySelector('[data-field="' + name + '"]'); }
		function announce(message) { field("status").textContent = message || ""; }
		function lang() { return options.lang && options.lang() === "ru" ? "ru" : "en"; }
		function t(key) { return TEXT[lang()][key]; }
		// Тексты — на языке игры в момент показа (строки — свои, не данные игрока: innerHTML)
		function localize() {
			var text = TEXT[lang()];
			root.querySelectorAll("[data-t]").forEach(function (element) { element.innerHTML = text[element.dataset.t]; });
			root.setAttribute("aria-label", text.dialog);
			field("close").setAttribute("aria-label", text.close);
			field("original-text").setAttribute("aria-label", text.original_area);
			field("shell").classList.toggle("sp-ru", lang() === "ru");
			field("title").textContent = text["title_" + step];
		}
		var methods = { google: false, password: true, mail: false };
		var step = "login", busy = false, previousFocus;
		function go(name) {
			step = name;
			root.querySelectorAll(".sl-step").forEach(function (form) { form.hidden = form.dataset.step !== name; });
			field("title").textContent = t("title_" + name);
			field("providers").hidden = name !== "login" || !methods.google;
			announce("");
			var first = root.querySelector('.sl-step[data-step="' + name + '"] input, .sl-step[data-step="' + name + '"] textarea');
			if (first && !root.hidden) first.focus({ preventScroll: true });
		}
		function value(name) { return field(name).value.trim(); }
		// Запрос к API: кнопки не жмутся, пока не ответил; done (ok, сообщение) от utils/account.js
		function run(call, args, after) {
			if (busy || !options[call]) return;
			busy = true; announce("…");
			options[call].apply(null, args.concat(function (ok, message) {
				busy = false; announce(message);
				if (after) after(ok);
			}));
		}
		function submit() {
			if (step === "login") {
				if (!value("login-email") || !field("login-password").value) { announce(t("need_login")); return; }
				run("onLogin", [value("login-email"), field("login-password").value], function (ok) { if (ok) field("login-password").value = ""; });
			} else if (step === "register") {
				if (!value("register-code")) { announce(t("need_code")); return; }
				run("onRegister", [value("register-email"), value("register-code"), field("register-password").value]);
			} else if (step === "forgot") {
				if (!value("forgot-code")) { announce(t("need_code")); return; }
				run("onReset", [value("forgot-email"), value("forgot-code"), field("forgot-password").value]);
			} else if (step === "original") {
				if (!value("original-text")) { announce(t("need_text")); return; }
				run("onOriginal", [value("original-text")]);
			}
		}
		root.addEventListener("submit", function (event) { event.preventDefault(); submit(); });
		root.addEventListener("click", function (event) {
			var target = event.target.closest("[data-go], [data-action]");
			if (!target) return;
			if (target.dataset.go) { go(target.dataset.go); return; }
			var action = target.dataset.action;
			if (action === "close" && options.onClose) options.onClose();
			else if (action === "google" && options.onGoogle) options.onGoogle();
			else if (action === "register-code") {
				if (!value("register-email")) { announce(t("need_email")); return; }
				run("onRegisterCode", [value("register-email")], function (ok) { if (ok) field("register-code").focus(); });
			} else if (action === "forgot-code") {
				if (!value("forgot-email")) { announce(t("need_email")); return; }
				run("onForgot", [value("forgot-email")], function (ok) { if (ok) field("forgot-code").focus(); });
			}
		});
		// Мышь и клавиши в окне — не игре (как у профиля); Escape закрывает окно
		["mousedown", "mouseup", "mousemove", "touchstart", "touchend"].forEach(function (type) {
			root.addEventListener(type, function (event) { event.stopPropagation(); });
		});
		["keydown", "keyup", "keypress"].forEach(function (type) {
			root.addEventListener(type, function (event) {
				event.stopPropagation();
				if (type === "keydown" && event.key === "Escape" && options.onClose) { event.preventDefault(); options.onClose(); }
			});
		});
		localize();
		return {
			// m — { google, password, mail }; original — строка starve_account из закладки (шаг «STARVE.IO ACCOUNT»)
			show: function (m, original) {
				methods = Object.assign(methods, m || {});
				localize();
				field("google").hidden = !methods.google;
				field("go-register").hidden = !methods.mail;
				field("go-forgot").hidden = !methods.mail;
				if (original) field("original-text").value = original;
				if (root.hidden) { previousFocus = document.activeElement; root.hidden = false; }
				go(original ? "original" : "login");
				if (original) announce(t("filled"));
			},
			hide: function () {
				if (root.hidden) return;
				root.hidden = true;
				if (previousFocus && previousFocus.isConnected) previousFocus.focus({ preventScroll: true });
			},
			announce: announce
		};
	}
	global.StarveLogin = { create: create };
})(window);
