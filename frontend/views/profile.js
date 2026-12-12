/* Shared by the live profile and its visual preview. All account text is
 * inserted with textContent; badge ownership comes from the account service. */
(function (global) {
	"use strict";
	var buildingPerk = { level: 3, title: "BUILDING PLACEMENT", image: "day-wooden-spikes-v2.png", description: "Place a building every 1 second", perk: true };
	var catalog = [];
	for (var level = 5; level <= 60; level += 5) {
		catalog.push({ id: 44 + level / 5, title: "Level " + level, image: "day-level" + level + ".png", level: level,
			description: "Awarded for reaching the Level " + level + " milestone." });
	}
	["Copper", "Iron", "Golden"].forEach(function (metal, index) {
		catalog.push({ id: 121 + index, title: metal + " Artist Medal", image: "day-accessory" + (110 + index) + ".png",
			description: "An artist medal awarded by Starve.io." });
	});
	// Перенос аккаунта со starve.io — на языке игры (options.lang: "ru" / "en"; владелец, 2026-11-27: русским — по-русски и
	// «перенос аккаунта», а не «импорт», с объяснением, что такое закладка). Ключ — data-t у элемента панели; строки свои
	// (не данные аккаунта), поэтому innerHTML
	var IMPORT_TEXT = {
		en: {
			button: "IMPORT FROM STARVE.IO", title: "IMPORT FROM STARVE.IO", label: "Import from Starve.io",
			step1: "Drag this button to your bookmarks bar: ", bookmark: "Starve2 import",
			hint: "Do not click it here: drag it with the mouse to the bookmarks bar (no bar? press <b>Ctrl+Shift+B</b>), then click the bookmark on starve.io.",
			step2: "Open <b>starve.io</b>, log in to your account there and click the bookmark. You come back here with the text filled in.",
			step3: "Press <b>IMPORT</b>.",
			manual: "No bookmarks bar? Copy the text by hand",
			manual1: "Open <b>starve.io</b> and log in to your account there.",
			manual2: "Press <b>F12</b>, open <b>Console</b>, type <code>copy(localStorage.starve_account)</code> and press <b>Enter</b>. The console answers <code>undefined</code>: that is normal, the text is already copied.",
			manual3: "Paste the copied text below and press <b>IMPORT</b>.",
			note: "Your golden bread, cosmetics and statistics move here once. Never give this text to anyone else: it opens your Starve.io account.",
			area: "Starve.io account text", cancel: "CANCEL", send: "IMPORT",
			paste: "Paste the text from starve.io first.", running: "Importing…",
			filled: "The text from starve.io is filled in. Press IMPORT to move your account here.",
			already: "Your Starve.io account is already imported.",
			// Панель «LOGIN & PASSWORD» (почта и пароль)
			sec_button: "LOGIN &amp; PASSWORD", sec_title: "LOGIN &amp; PASSWORD", sec_label: "Login and password",
			email_label: "E-mail", send_code: "SEND CODE", code_label: "Code from the e-mail", add_email: "ADD E-MAIL",
			email_shown: "E-mail: ", old_label: "Current password", new_label: "New password (8 or more characters)",
			save_password: "SAVE PASSWORD",
			note_add: "Add your e-mail, then set a password: you can always log in with them, even if Google login is turned off.",
			note_nomail: "E-mails cannot be sent right now, so you cannot add an e-mail yet. Try again later.",
			note_change: "You can log in with your e-mail and password. Change the password here.",
			note_set: "Set a password: you can always log in with your e-mail and this password, even if Google login is turned off.",
			enter_email: "Enter your e-mail first.", enter_code: "Press SEND CODE and enter the code from the e-mail.",
			enter_password: "Enter a new password."
		},
		ru: {
			button: "ПЕРЕНОС СО STARVE.IO", title: "ПЕРЕНОС АККАУНТА СО STARVE.IO", label: "Перенос аккаунта со Starve.io",
			step1: "Перетащите мышкой эту кнопку на панель закладок браузера — полоску под адресной строкой (не видно её — нажмите <b>Ctrl+Shift+B</b>): ",
			bookmark: "Перенос в Starve2",
			hint: "Здесь нажимать не нужно: перетащите кнопку мышкой на панель закладок, а нажмите эту закладку уже на starve.io.",
			step2: "Откройте <b>starve.io</b>, войдите там в свой аккаунт и нажмите эту закладку. Вы вернётесь сюда, текст подставится сам.",
			step3: "Нажмите <b>ПЕРЕНЕСТИ</b>.",
			manual: "Нет панели закладок? Скопируйте текст вручную",
			manual1: "Откройте <b>starve.io</b> и войдите там в свой аккаунт.",
			manual2: "Нажмите <b>F12</b>, откройте вкладку <b>Console</b>, введите <code>copy(localStorage.starve_account)</code> и нажмите <b>Enter</b>. Консоль ответит <code>undefined</code> — так и должно быть, текст уже скопирован.",
			manual3: "Вставьте скопированный текст ниже и нажмите <b>ПЕРЕНЕСТИ</b>.",
			note: "Золотой хлеб, косметика и статистика переносятся сюда один раз. Никому не давайте этот текст: по нему входят в ваш аккаунт Starve.io.",
			area: "Текст аккаунта Starve.io", cancel: "ОТМЕНА", send: "ПЕРЕНЕСТИ",
			paste: "Сначала вставьте текст со starve.io.", running: "Переносим…",
			filled: "Текст со starve.io подставлен. Нажмите ПЕРЕНЕСТИ, чтобы перенести аккаунт сюда.",
			already: "Ваш аккаунт Starve.io уже перенесён.",
			sec_button: "ВХОД И ПАРОЛЬ", sec_title: "ВХОД И ПАРОЛЬ", sec_label: "Вход и пароль",
			email_label: "Почта", send_code: "ОТПРАВИТЬ КОД", code_label: "Код из письма", add_email: "ДОБАВИТЬ ПОЧТУ",
			email_shown: "Почта: ", old_label: "Текущий пароль", new_label: "Новый пароль (от 8 символов)",
			save_password: "СОХРАНИТЬ ПАРОЛЬ",
			note_add: "Добавьте почту и задайте пароль: по ним можно войти всегда, даже если вход через Google выключат.",
			note_nomail: "Письма сейчас не отправляются, поэтому почту пока не добавить. Попробуйте позже.",
			note_change: "Вы можете входить по почте и паролю. Здесь можно сменить пароль.",
			note_set: "Задайте пароль: по почте и этому паролю можно войти всегда, даже если вход через Google выключат.",
			enter_email: "Сначала введите почту.", enter_code: "Нажмите ОТПРАВИТЬ КОД и введите код из письма.",
			enter_password: "Введите новый пароль."
		}
	};
	function number(value) { return Math.max(0, Number(value) || 0); }
	function format(value) { return Math.round(number(value)).toLocaleString("en-US"); }
	function days(value) { return number(value).toLocaleString("en-US", { maximumFractionDigits: 1 }) + " days"; }
	// Give the early milestones extra room for the separate level 3 perk.
	function rewardPosition(level) { return (Math.min(level - 1, 4) * 2 + Math.max(level - 5, 0)) / 63 * 100; }
	function avatarForLevel(level) {
		var index = Math.min(14, Math.max(0, Math.floor((number(level) + 2) / 2) - 1));
		return "avatar-player" + (index || "") + ".png";
	}
	// Native PNG canvas widths and the brown circle beneath each avatar. The PNGs
	// include unequal transparent padding; fit the rim in sprite coordinates.
	var avatarWidths = [167, 182, 183, 182, 182, 197, 182, 197, 197, 197, 197, 197, 197, 197, 197];
	function fitAvatar(portrait, name) {
		var match = /^avatar-player(\d*)\.png$/.exec(name);
		var index = match ? Math.min(14, Number(match[1]) || 0) : 13;
		var centerX = index === 0 ? 71.5 : index === 2 ? 64.5 : 63.5;
		var centerY = index === 0 ? 57.5 : 52.5;
		var radius = index === 0 ? 94.5 : 103.5;
		var values = { "source-width": avatarWidths[index], "crop-width": centerX + radius,
			"crop-height": centerY + radius, "center-x": centerX, "center-y": centerY, "radius": radius };
		Object.keys(values).forEach(function (key) { portrait.style.setProperty("--sp-avatar-" + key, values[key]); });
	}
	function ownedBadges(accessories, equippedId) {
		return catalog.filter(function (badge) { return accessories && accessories[badge.id] > 0; }).map(function (badge) {
			return Object.assign({}, badge, { equipped: badge.id === equippedId });
		});
	}
	function create(root, options) {
		options = options || {};
		var assetBase = options.assetBase || "img/";
		function asset(name) { return options.resolveAsset ? options.resolveAsset(name) : assetBase + name; }
		function sprite(stem, hover, pressed) {
			return '<span class="sp-sprite" aria-hidden="true"><img class="sp-sprite-out" src="' + asset(stem + '-out.png') + '" alt=""><img class="sp-sprite-in" src="' + asset(stem + '-' + (hover || 'in') + '.png') + '" alt=""><img class="sp-sprite-click" src="' + asset(stem + '-' + (pressed || 'click') + '.png') + '" alt=""></span>';
		}
		function accountAction(action, label, stem, hover, pressed, inline) {
			return '<button type="button" class="sp-icon-action' + (inline ? ' sp-inline-action' : '') + '" data-action="' + action + '" aria-label="' + label + '" title="' + label + '">' + sprite(stem, hover, pressed) + '<span class="sp-action-label">' + label + '</span></button>';
		}
		var data = {}, previousFocus, selectedBadge, selectedMilestone, progressionKey, centerRewards = true, renaming = false;
		var levelRewards = [buildingPerk].concat(catalog.filter(function (badge) { return !!badge.level; }));
		root.classList.add("starve-profile");
		root.hidden = true;
		root.setAttribute("role", "dialog");
		root.setAttribute("aria-label", "Your profile");
		root.tabIndex = -1;
		root.innerHTML = '<div class="sp-shell">' +
			'<div class="sp-body"><section class="sp-identity" aria-label="Account overview"><div class="sp-portrait"><img data-field="avatar" alt=""><span class="sp-level">LVL <b data-field="level"></b></span></div>' +
			'<div class="sp-player"><div class="sp-name-row"><h2 data-field="name"></h2><input type="text" class="sp-name-input" data-field="name-input" maxlength="16" autocomplete="off" spellcheck="false" aria-label="New name" hidden>' + accountAction("rename", "Rename", "modify-name", null, null, true) + '</div><div class="sp-progress-caption"><span>Level <b data-field="level-current"></b></span><span data-field="next-level"></span></div><div class="sp-progress" role="progressbar" aria-label="Progress to next level" aria-valuemin="0" aria-valuemax="100"><div data-field="xp-fill"></div></div><p class="sp-xp-note" data-field="xp-note"></p></div>' +
			'<div class="sp-wallet"><img src="' + asset('golden-bread.png') + '" alt=""><div><b data-field="bread"></b><span>Golden bread</span></div></div></section>' +
			'<section class="sp-statistics" aria-label="Survival statistics"><div class="sp-section-heading"><div><h3>STATISTICS</h3><p data-field="record-label">All modes combined</p></div><label class="sp-season-label">Season<select data-field="season" aria-label="Statistics season"></select></label></div>' +
			'<div class="sp-modes" role="group" aria-label="Game mode">' +
			[[-1,"All modes","total"],[0,"Normal","normal"],[4,"Forest","forest"],[2,"Zombies","zombie"],[3,"Vampires","vampire"]].map(function (mode) { return '<button type="button" class="sp-mode" data-mode="' + mode[0] + '" aria-label="' + mode[1] + '" title="' + mode[1] + '" aria-pressed="false">' + sprite(mode[2] + "-profile") + '</button>'; }).join("") + '</div>' +
			'<div class="sp-stats"><article class="sp-stat"><div><span data-field="time-label">Days survived</span><b data-field="time"></b></div></article><article class="sp-stat"><div><span data-field="kills-label">Total kills</span><b data-field="kills"></b></div></article><article class="sp-stat sp-stat-score"><div><span data-field="score-label">Total score</span><b data-field="score"></b></div></article></div></section>' +
			'<section class="sp-progression" aria-label="Level progression"><div class="sp-section-heading"><div><h3>PROGRESSION</h3><p data-field="progression-caption"></p></div><div class="sp-road-controls" role="group" aria-label="Browse level rewards"><button type="button" class="sp-road-arrow sp-text-button" data-scroll-rewards="-1" aria-label="Earlier rewards"><img src="' + asset('arrow-left.png') + '" alt=""></button><button type="button" class="sp-text-button" data-action="current-level">MY LEVEL</button><button type="button" class="sp-road-arrow sp-text-button" data-scroll-rewards="1" aria-label="Later rewards"><img src="' + asset('arrow-right.png') + '" alt=""></button></div></div>' +
			'<div class="sp-reward-scroller" data-field="reward-scroller"><div class="sp-reward-track"><div class="sp-reward-plot" data-field="reward-plot"><div class="sp-reward-rail" data-field="reward-progress" role="progressbar" aria-label="Level reward progression" aria-valuemin="1" aria-valuemax="60"><div data-field="reward-fill"></div></div><span class="sp-road-current" data-field="reward-current"></span><div class="sp-road-origin" aria-label="Level 1, start"><span class="sp-reward-node"></span><b>LVL 1</b><small>START</small></div><div data-field="reward-milestones" role="group" aria-label="Level rewards"></div></div></div></div>' +
			'<div class="sp-reward-details"><div class="sp-reward-preview" aria-live="polite"><span class="sp-badge-art is-level"><img data-field="reward-image" alt=""></span><div><b data-field="reward-title"></b><span data-field="reward-description"></span><small data-field="reward-state"></small></div></div><div class="sp-building-perk" data-field="building-perk"><img src="' + asset('day-wooden-spikes-v2.png') + '" alt=""><div><b>BUILDING PLACEMENT</b><span>Place a building every <strong>1 second</strong></span><small data-field="perk-state"></small></div></div></div></section>' +
			'<section class="sp-badges" aria-label="Your badges"><div class="sp-section-heading"><div><h3>BADGES <span class="sp-count" data-field="badge-count"></span></h3><p>Your unlocked badges</p></div><button type="button" class="sp-text-button" data-action="cosmetics">COSMETICS</button></div><div class="sp-badge-grid" data-field="badges"></div><div class="sp-badge-detail" data-field="badge-detail" aria-live="polite"></div></section>' +
			'<footer class="sp-footer"><div class="sp-account-id"><span>ACCOUNT ID</span><div class="sp-id-row"><b data-field="account-id"></b>' + accountAction("copy", "Copy ID", "copy-id-button", "hover", "active", true) + '</div></div><div class="sp-actions"><button type="button" class="sp-text-button sp-import-open" data-action="security" data-field="security-button" data-t="sec_button"></button><button type="button" class="sp-text-button sp-import-open" data-action="import" data-field="import-button" data-t="button"></button>' + accountAction("logout", "Log out", "logout") + '</div></footer>' +
			// Импорт с оригинала (наше, не из окна оригинала): строка starve_account из localStorage starve.io → onImport.
			// Основной способ — закладка (options.importLink, account_import_link), запасной — руками через консоль.
			// Тексты — IMPORT_TEXT по data-t (localizeImport), на языке игры
			'<section class="sp-import" data-field="import-panel" hidden><h3 data-t="title"></h3>' +
			'<ol data-field="import-easy"><li><span data-t="step1"></span><a class="sp-import-bookmarklet" data-field="import-bookmarklet" data-t="bookmark" href="#" draggable="true"></a><span class="sp-import-hint" data-field="import-hint" data-t="hint" hidden></span></li><li data-t="step2"></li><li data-t="step3"></li></ol>' +
			'<details class="sp-import-manual"><summary data-t="manual"></summary><ol><li data-t="manual1"></li><li data-t="manual2"></li><li data-t="manual3"></li></ol></details>' +
			'<p class="sp-import-note" data-t="note"></p>' +
			'<textarea data-field="import-text" rows="3" spellcheck="false" autocomplete="off"></textarea>' +
			'<div class="sp-import-actions"><button type="button" class="sp-text-button" data-action="import-cancel" data-t="cancel"></button><button type="button" class="sp-text-button" data-action="import-send" data-field="import-send" data-t="send"></button></div></section>' +
			// Почта и пароль (наше; владелец, 2026-11-26): запасной вход, если вход Google выключат. Нет почты — сначала почта по коду
			// (onEmailCode, onEmailConfirm), потом пароль (onPassword); пароль уже есть — сменить, со старым
			'<section class="sp-import sp-security" data-field="security-panel" hidden><h3 data-t="sec_title"></h3>' +
			'<p class="sp-import-note" data-field="security-note"></p>' +
			'<div data-field="security-email"><label class="sl-field"><span data-t="email_label"></span><input type="email" data-field="sec-email" maxlength="254" autocomplete="email" spellcheck="false"></label>' +
			'<div class="sp-import-actions"><button type="button" class="sp-text-button" data-action="sec-email-code" data-t="send_code"></button></div>' +
			'<label class="sl-field"><span data-t="code_label"></span><input type="text" data-field="sec-code" maxlength="6" inputmode="numeric" autocomplete="one-time-code"></label>' +
			'<div class="sp-import-actions"><button type="button" class="sp-text-button" data-action="security-cancel" data-t="cancel"></button><button type="button" class="sp-text-button" data-action="sec-email-confirm" data-t="add_email"></button></div></div>' +
			'<div data-field="security-password"><p class="sl-email"><span data-t="email_shown"></span><b data-field="sec-email-shown"></b></p>' +
			'<label class="sl-field" data-field="sec-old-row"><span data-t="old_label"></span><input type="password" data-field="sec-old" maxlength="128" autocomplete="current-password"></label>' +
			'<label class="sl-field"><span data-t="new_label"></span><input type="password" data-field="sec-new" maxlength="128" autocomplete="new-password"></label>' +
			'<div class="sp-import-actions"><button type="button" class="sp-text-button" data-action="security-cancel" data-t="cancel"></button><button type="button" class="sp-text-button" data-action="sec-password" data-t="save_password"></button></div></div></section>' +
			'<div class="sp-status" role="status" data-field="status"></div></div></div>';
		function field(name) { return root.querySelector('[data-field="' + name + '"]'); }
		function set(name, value) { field(name).textContent = value; }
		function announce(message) { set("status", message); }
		// Rename turns the name into a field; onRename then confirms the new name and its price.
		function editName(editing) {
			var input = field("name-input"), button = root.querySelector('[data-action="rename"]'), label = editing ? "Save name" : "Rename";
			if (!editing && document.activeElement === input) button.focus({ preventScroll: true });
			renaming = editing; field("name").hidden = editing; input.hidden = !editing;
			button.setAttribute("aria-label", label); button.title = label;
			if (editing) { input.value = data.name || ""; input.focus(); input.select(); }
		}
		function submitName() {
			var name = field("name-input").value.trim();
			if (!name) { announce("Your name needs 1 to 16 characters."); return; }
			editName(false);
			if (name !== data.name && options.onRename) options.onRename(name, announce);
		}
		// Импорт: панель под подвалом; onImport (текст, done (ok, сообщение)) — запрос к API
		var importing = false;
		// Язык панели переноса — язык игры на момент показа (options.lang; в меню его можно сменить в любой момент)
		function importLang() { return options.lang && options.lang() === "ru" ? "ru" : "en"; }
		function importText(key) { return IMPORT_TEXT[importLang()][key]; }
		// Закладка — код от account_import_link (javascript:…, функция от языка: свои alert на starve.io); нет её — только
		// ручной способ, сразу раскрытый
		function localizeImport() {
			var lang = importLang(), text = IMPORT_TEXT[lang];
			root.querySelectorAll("[data-t]").forEach(function (element) { element.innerHTML = text[element.dataset.t]; });
			field("import-panel").setAttribute("aria-label", text.label);
			// По-русски — шрифт с кириллицей на весь блок (profile_style.css, sp-ru): иначе кириллица и латиница разного размера
			field("security-panel").setAttribute("aria-label", text.sec_label);
			[field("import-button"), field("import-panel"), field("security-button"), field("security-panel"), field("status")]
				.forEach(function (element) { element.classList.toggle("sp-ru", lang === "ru"); });
			field("import-text").setAttribute("aria-label", text.area);
			var link = typeof options.importLink === "function" ? options.importLink(lang) : options.importLink;
			if (link) field("import-bookmarklet").href = link;
		}
		if (!options.importLink) { field("import-easy").hidden = true; root.querySelector(".sp-import-manual").open = true; }
		localizeImport();
		function showImport(on) {
			field("import-panel").hidden = !on;
			if (on) { localizeImport(); field("import-panel").scrollIntoView({ block: "nearest" }); field("import-text").focus({ preventScroll: true }); }
			else { field("import-text").value = ""; field("import-hint").hidden = true; }
		}
		function sendImport() {
			var text = field("import-text").value.trim();
			if (!text) { announce(importText("paste")); return; }
			if (importing || !options.onImport) return;
			importing = true; field("import-send").disabled = true; announce(importText("running"));
			options.onImport(text, function (ok, message) {
				importing = false; field("import-send").disabled = false;
				if (ok) showImport(false);
				announce(message);
				// Строка статуса — в самом низу окна, под панелями: ответ импорта (и ошибка) должен быть виден сразу
				if (message) field("status").scrollIntoView({ block: "nearest" });
			});
		}
		// Почта и пароль: панель под подвалом, как импорт. Шаг — по профилю: нет почты — почта по коду, есть — пароль
		var securing = false;
		function renderSecurity() {
			var email = data.email || "";
			field("security-email").hidden = !!email;
			field("security-password").hidden = !email;
			field("sec-email-shown").textContent = email;
			field("sec-old-row").hidden = !data.hasPassword;
			field("security-note").textContent = importText(!email ? (data.mail ? "note_add" : "note_nomail") : data.hasPassword ? "note_change" : "note_set");
		}
		function showSecurity(on) {
			field("security-panel").hidden = !on;
			["sec-email", "sec-code", "sec-old", "sec-new"].forEach(function (name) { if (!on || name !== "sec-email") field(name).value = ""; });
			if (!on) return;
			renderSecurity();
			field("security-panel").scrollIntoView({ block: "nearest" });
			var first = field(data.email ? (data.hasPassword ? "sec-old" : "sec-new") : "sec-email");
			first.focus({ preventScroll: true });
		}
		// Запрос к API: пока не ответил, второй не уходит; done (ok, сообщение) от utils/account.js
		function security(call, args, after) {
			if (securing || !options[call]) return;
			securing = true; announce("…");
			options[call].apply(null, args.concat(function (ok, message) {
				securing = false; announce(message);
				if (after) after(ok);
			}));
		}
		function securityAction(name) {
			var value = function (field_name) { return field(field_name).value.trim(); };
			if (name === "sec-email-code") {
				if (!value("sec-email")) { announce(importText("enter_email")); return; }
				security("onEmailCode", [value("sec-email")], function (ok) { if (ok) field("sec-code").focus(); });
			} else if (name === "sec-email-confirm") {
				if (!value("sec-code")) { announce(importText("enter_code")); return; }
				security("onEmailConfirm", [value("sec-email"), value("sec-code")], function (ok) { if (ok) { renderSecurity(); field("sec-new").focus(); } });
			} else if (name === "sec-password") {
				if (!field("sec-new").value) { announce(importText("enter_password")); return; }
				security("onPassword", [field("sec-new").value, field("sec-old").value], function (ok) {
					if (ok) { field("sec-old").value = ""; field("sec-new").value = ""; renderSecurity(); }
				});
			}
		}
		function rewardScrollState() {
			var scroller = field("reward-scroller"), end = scroller.scrollWidth - scroller.clientWidth;
			root.querySelector('[data-scroll-rewards="-1"]').disabled = scroller.scrollLeft <= 1;
			root.querySelector('[data-scroll-rewards="1"]').disabled = scroller.scrollLeft >= end - 1;
		}
		function centerCurrentLevel() {
			if (root.hidden) { centerRewards = true; return; }
			var scroller = field("reward-scroller");
			scroller.scrollLeft = Math.max(0, field("reward-plot").offsetLeft + field("reward-current").offsetLeft - scroller.clientWidth / 2);
			centerRewards = false;
			rewardScrollState();
		}
		function selectReward(rewardLevel) {
			var badge = levelRewards.find(function (reward) { return reward.level === rewardLevel; });
			if (!badge) return;
			selectedMilestone = rewardLevel;
			var level = Math.max(1, Math.floor(number(data.level)));
			var owned = !badge.perk && (data.badges || []).some(function (item) { return item.id === badge.id; });
			field("reward-image").src = asset(badge.image);
			field("reward-image").parentElement.classList.toggle("is-level", !badge.perk);
			field("reward-image").parentElement.classList.toggle("is-perk", !!badge.perk);
			set("reward-title", badge.perk ? badge.title : "LEVEL " + rewardLevel + " BADGE");
			set("reward-description", badge.perk ? badge.description : rewardLevel === 5 ? "Your first level badge" : "A badge for reaching level " + rewardLevel);
			set("reward-state", owned ? "OWNED" : level >= rewardLevel ? (badge.perk ? "LEVEL " + rewardLevel + " · UNLOCKED" : "LEVEL REACHED") : "UNLOCKS AT LEVEL " + rewardLevel + " · " + (rewardLevel - level) + " " + (rewardLevel - level === 1 ? "level" : "levels") + " to go");
			root.querySelectorAll("[data-reward-level]").forEach(function (button) { button.setAttribute("aria-pressed", String(Number(button.dataset.rewardLevel) === rewardLevel)); });
		}
		// Presentation only: this never grants a badge or changes a placement timer.
		function renderProgression(level, xp) {
			level = Math.max(1, Math.floor(level));
			var next = levelRewards.find(function (badge) { return badge.level > level; });
			var key = String(data.accountId || "") + ":" + level;
			if (key !== progressionKey) { selectedMilestone = next ? next.level : 60; centerRewards = true; progressionKey = key; }
			var progress = Math.min(60, level + xp), percent = rewardPosition(progress);
			set("progression-caption", next ? "Level " + level + " · Next milestone: level " + next.level : "Level " + level + " · All listed milestones reached");
			set("reward-current", "YOU · LVL " + level);
			field("reward-current").style.left = percent + "%";
			field("reward-fill").style.width = percent + "%";
			field("reward-progress").setAttribute("aria-valuenow", String(progress));
			field("reward-progress").setAttribute("aria-valuetext", "Level " + level + (next ? ", " + Math.round(xp * 100) + "% toward level " + (level + 1) + "; next reward at level " + next.level : "; all listed reward milestones reached"));
			var milestones = field("reward-milestones");
			if (!milestones.children.length) {
				levelRewards.forEach(function (badge) {
					var button = document.createElement("button"); button.type = "button"; button.className = "sp-reward"; button.dataset.rewardLevel = badge.level; button.style.left = rewardPosition(badge.level) + "%";
					button.innerHTML = '<span class="sp-reward-node" aria-hidden="true"></span><span class="sp-badge-art ' + (badge.perk ? 'is-perk' : 'is-level') + '"><img src="' + asset(badge.image) + '" alt=""></span><b>LVL ' + badge.level + '</b><small></small>';
					milestones.appendChild(button);
				});
			}
			root.querySelectorAll("[data-reward-level]").forEach(function (button) {
				var at = Number(button.dataset.rewardLevel), reached = level >= at;
				button.classList.toggle("is-reached", reached); button.classList.toggle("is-next", !!next && next.level === at);
				button.querySelector("small").textContent = reached ? "REACHED" : next && next.level === at ? "UP NEXT" : "LOCKED";
				button.setAttribute("aria-label", "Level " + at + ": " + (at === buildingPerk.level ? "building placement every 1 second" : "level " + at + " badge") + (reached ? ", level reached" : ", unlocks at level " + at));
			});
			field("building-perk").classList.toggle("is-unlocked", level >= buildingPerk.level);
			set("perk-state", level >= buildingPerk.level ? "LEVEL " + buildingPerk.level + " · UNLOCKED" : "UNLOCKS AT LEVEL " + buildingPerk.level);
			selectReward(selectedMilestone);
			if (centerRewards) centerCurrentLevel(); else rewardScrollState();
		}
		field("reward-scroller").addEventListener("scroll", rewardScrollState, { passive: true });
		if (global.ResizeObserver) { new global.ResizeObserver(rewardScrollState).observe(field("reward-scroller")); }
		function detail(badge) {
			selectedBadge = badge.id;
			set("badge-detail", badge.title + " · " + (badge.equipped ? "Currently equipped. " : "") + badge.description);
			root.querySelectorAll("[data-badge]").forEach(function (button) { button.setAttribute("aria-pressed", String(Number(button.dataset.badge) === badge.id)); });
		}
		root.addEventListener("click", function (event) {
			var reward = event.target.closest("[data-reward-level]");
			if (reward) { selectReward(Number(reward.dataset.rewardLevel)); return; }
			var scroll = event.target.closest("[data-scroll-rewards]");
			if (scroll) { var viewport = field("reward-scroller"); viewport.scrollLeft += Number(scroll.dataset.scrollRewards) * Math.max(180, viewport.clientWidth * 0.75); rewardScrollState(); return; }
			if (event.target.closest('[data-action="current-level"]')) { centerCurrentLevel(); return; }
			var mode = event.target.closest("[data-mode]");
			if (mode) { if (options.onMode) options.onMode(Number(mode.dataset.mode)); return; }
			// Закладку жмут на starve.io, не здесь: тут клик — только подсказка
			if (event.target.closest('[data-field="import-bookmarklet"]')) { event.preventDefault(); field("import-hint").hidden = false; return; }
			var action = event.target.closest("[data-action]");
			if (!action) return;
			if (action.dataset.action === "rename") { if (renaming) submitName(); else editName(true); return; }
			if (action.dataset.action === "import") { showImport(field("import-panel").hidden); return; }
			if (action.dataset.action === "import-cancel") { showImport(false); return; }
			if (action.dataset.action === "import-send") { sendImport(); return; }
			if (action.dataset.action === "security") { showSecurity(field("security-panel").hidden); return; }
			if (action.dataset.action === "security-cancel") { showSecurity(false); return; }
			if (action.dataset.action.indexOf("sec-") === 0) { securityAction(action.dataset.action); return; }
			var callbacks = { close: "onClose", cosmetics: "onCosmetics", copy: "onCopyId", logout: "onLogout" };
			var callback = options[callbacks[action.dataset.action]];
			if (callback) callback(data, announce, selectedBadge);
		});
		["mousedown", "mouseup", "mousemove", "touchstart", "touchend"].forEach(function (type) {
			root.addEventListener(type, function (event) { event.stopPropagation(); });
		});
		// Закладку тащат на панель закладок, а body игры запрещает перетаскивание всему (utils/canvas.js, game_body.ondragstart
		// → false; владелец, 2026-11-27: кнопка не тащилась) — до body dragstart закладки не доходит
		root.addEventListener("dragstart", function (event) {
			if (event.target.closest && event.target.closest('[data-field="import-bookmarklet"]')) event.stopPropagation();
		});
		field("season").addEventListener("change", function (event) { if (options.onSeason) options.onSeason(Number(event.target.value)); });
		// Escape leaves the field, not the profile.
		field("name-input").addEventListener("keydown", function (event) {
			if (event.key === "Enter") { event.preventDefault(); submitName(); }
			else if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); editName(false); }
		});
		// Поля почты и пароля: клавиши дальше не идут; Enter — кнопка своего шага, Escape закрывает панель, а не профиль
		var SECURITY_ENTER = { "sec-email": "sec-email-code", "sec-code": "sec-email-confirm", "sec-old": "sec-password", "sec-new": "sec-password" };
		Object.keys(SECURITY_ENTER).forEach(function (name) {
			["keydown", "keyup"].forEach(function (type) {
				field(name).addEventListener(type, function (event) {
					event.stopPropagation();
					if (type !== "keydown") return;
					if (event.key === "Escape") { event.preventDefault(); showSecurity(false); }
					else if (event.key === "Enter") { event.preventDefault(); securityAction(SECURITY_ENTER[name]); }
				});
			});
		});
		// Поле импорта: клавиши дальше не идут; Escape закрывает панель, а не профиль
		["keydown", "keyup"].forEach(function (type) {
			field("import-text").addEventListener(type, function (event) {
				event.stopPropagation();
				if (type === "keydown" && event.key === "Escape") { event.preventDefault(); showImport(false); }
			});
		});
		root.addEventListener("keydown", function (event) {
			if (event.key === "Escape" && options.onClose) { event.preventDefault(); event.stopPropagation(); options.onClose(); }
		});
		function render(value) {
			data = value || {};
			var level = Math.max(1, number(data.level)), xp = Math.min(1, number(data.xp));
			set("name", data.name || "Starver"); set("level", level); set("level-current", level);
			set("next-level", "Level " + (level + 1));
			set("xp-note", data.xpRemaining === undefined ? Math.round(xp * 100) + "% to your next level" : format(data.xpRemaining) + " XP to level " + (level + 1));
			field("xp-fill").style.width = (xp * 100) + "%";
			root.querySelector(".sp-progress").setAttribute("aria-valuenow", String(Math.round(xp * 100)));
			var avatar = data.avatar || avatarForLevel(level);
			fitAvatar(root.querySelector(".sp-portrait"), avatar);
			field("avatar").src = asset(avatar);
			set("bread", format(data.bread)); set("account-id", data.accountId || "—");
			field("import-button").hidden = !!data.imported;
			if (!field("security-panel").hidden) renderSecurity();
			if (data.imported) showImport(false);
			var season = field("season"), count = Math.max(1, number(data.seasonCount));
			if (season.options.length !== count) {
				season.textContent = "";
				for (var i = count - 1; i >= 0; i--) { var option = document.createElement("option"); option.value = i; option.textContent = "Season " + (i + 1) + (i === count - 1 ? " · Current" : ""); season.appendChild(option); }
			}
			season.value = data.season === undefined ? count - 1 : data.season;
			var all = Number(data.mode) === -1 || data.mode === undefined;
			set("record-label", all ? "All modes combined" : "Your best single-run records");
			set("time-label", all ? "Days survived" : "Longest survival"); set("kills-label", all ? "Total kills" : "Best kills"); set("score-label", all ? "Total score" : "Best score");
			root.querySelectorAll("[data-mode]").forEach(function (button) { button.setAttribute("aria-pressed", String(Number(button.dataset.mode) === (all ? -1 : Number(data.mode)))); });
			var stats = data.stats || {};
			set("time", typeof stats.time === "string" ? stats.time : days(stats.time)); set("kills", format(stats.kills)); set("score", format(stats.score));
			renderProgression(level, xp);
			var badges = (data.badges || []).slice().sort(function (a, b) { return Number(!!b.equipped) - Number(!!a.equipped); }), grid = field("badges"); grid.textContent = ""; set("badge-count", badges.length);
			if (!badges.length) { var empty = document.createElement("p"); empty.className = "sp-badge-empty"; empty.textContent = "Your first badge is waiting. Reach the Level 5 milestone to earn it."; grid.appendChild(empty); }
			badges.forEach(function (badge) {
				var button = document.createElement("button"); button.type = "button"; button.className = "sp-badge" + (badge.equipped ? " is-equipped" : ""); button.dataset.badge = badge.id;
				button.title = badge.title + ": " + badge.description;
				button.setAttribute("aria-label", badge.title + (badge.equipped ? ", currently equipped" : ", unlocked"));
				var art = document.createElement("span"); art.className = "sp-badge-art" + (badge.level ? " is-level" : "");
				var image = document.createElement("img"); image.src = asset(badge.image); image.alt = ""; art.appendChild(image);
				var title = document.createElement("b"); title.textContent = badge.title;
				var note = document.createElement("span"); note.textContent = badge.equipped ? "EQUIPPED" : "UNLOCKED";
				if (badge.equipped) { var check = document.createElement("img"); check.className = "sp-equipped-mark"; check.src = asset("agree.png"); check.alt = ""; button.appendChild(check); }
				button.append(art, title, note); button.addEventListener("click", function () { detail(badge); }); grid.appendChild(button);
			});
			if (badges.length) detail(badges.find(function (badge) { return badge.id === selectedBadge; }) || badges.find(function (badge) { return badge.equipped; }) || badges[badges.length - 1]);
			else set("badge-detail", "Earned badges are kept in your cosmetics collection.");
			set("status", "");
		}
		// Пришли закладкой со starve.io: панель импорта открыта, поле заполнено — IMPORT игрок жмёт сам
		function openImport(text) {
			if (data.imported) { announce(importText("already")); return; }
			showImport(true);
			field("import-text").value = text;
			announce(importText("filled"));
		}
		return { render: render, openImport: openImport, show: function () { localizeImport(); if (root.hidden) { previousFocus = document.activeElement; root.hidden = false; root.focus({ preventScroll: true }); centerCurrentLevel(); } }, hide: function () { if (renaming) editName(false); if (!root.hidden) { root.hidden = true; if (previousFocus && previousFocus.isConnected) previousFocus.focus({ preventScroll: true }); } }, announce: announce };
	}
	global.StarveProfile = { create: create, ownedBadges: ownedBadges, badgeCatalog: catalog, avatarForLevel: avatarForLevel };
})(window);
