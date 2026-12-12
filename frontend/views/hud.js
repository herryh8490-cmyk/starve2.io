/* HUD — как у нового клиента оригинала (debug/webcrack_client.js: ядро HUD — 12 элементов, редактор #hud_editor;
   владелец, 2026-11-21). Каждый элемент экрана (лидерборд, миникарта, полоски, инвентарь, крафт…) можно сдвинуть,
   увеличить (50…200 %) и сделать прозрачным (0 % — спрятан). Привязка — к ближайшей трети экрана (левый / центр / правый
   край, так же по высоте): при другом размере окна элемент держится своего края. Хранится в localStorage «starve_hud»:
   { v : 1, s : привязка к направляющим 0 / 1, w : { имя : [ax, ay, x, y, размер, прозрачность] } } (x, y — null, если
   элемент только увеличен или прозрачен, а не сдвинут). Рисуется элемент между HUD.begin и HUD.end (сдвиг, масштаб и
   прозрачность на ctx), кнопки внутри получают мышь в своих координатах (HUD.map в gui.js, info.hud у кнопки).
   Подъём (shift): полоски, миникарта и приветствие сами поднимаются над инвентарём (и полоски — над кнопками открытой
   станции); это не место элемента, а сдвиг поверх него — рамка редактора и перетаскивание его учитывают (у оригинала так же).
   Возвращено как у оригинала (владелец, 2026-12-04: «вернём как было»; новый клиент оригинала — та же треть,
   debug/1796071245-ejpSVPkUJ.readable.js): 2026-11-28 было своё правило — по ширине сдвиг от центра экрана, элементы — твёрдые
   коробки, толкают друг друга (HUD.layout); при зуме браузера (Ctrl +/−) лидерборд и соседи разъезжались, меняли размер и
   выталкивали друг друга. Раскладки, сохранённые тогда (в них есть a — окно, при котором расставляли), resolve переводит в
   треть: место при том окне — то же, привязка — как при отпускании там же (from_center), и пересохраняет */
var HUD = (function () {

	var VERSION = 1, KEY = "starve_hud";
	var MIN_SCALE = 0.5, MAX_SCALE = 2, MAX_OFFSET = 10000, EPS = 0.01, ROUND = 100;
	var MENU_HIDDEN_ALPHA = 0.35;   // меню спрятано — кнопка настроек всё равно видна (оригинал), чтобы вернуть HUD
	var MODE_NONE = 0, MODE_ALPHA = 1, MODE_MOVE = 2, MODE_HIDDEN = 3;
	var snap = 1;                   // привязка к направляющим в редакторе

	function third (v) { return (v < 1 / 3) ? 0 : (v > 2 / 3) ? 1 : 0.5; }
	function unit (v) { return Math.min (1, Math.max (0, v)); }
	function round2 (v) { return Math.round (v * ROUND) / ROUND; }
	function clamp_scale (v) { return Math.min (MAX_SCALE, Math.max (MIN_SCALE, v)); }
	function clamp_alpha (v) { return Math.min (1, Math.max (0, v)); }
	function finite (v) { return typeof v === "number" && isFinite (v); }

	/* ---------- Элемент ---------- */

	function Element (name, label, ax, ay, rect) {

		this.name = name;
		this.label = label;
		this.def_ax = ax;             // привязка по умолчанию: 0 — левый / верхний край, 0.5 — центр, 1 — правый / нижний
		this.def_ay = ay;
		this.rect = rect;             // где элемент стоит сам по себе (без HUD), в пикселях экрана
		this.box = { left : 0, top : 0, width : 0, height : 0 };
		this.custom = 0;              // игрок что-то менял
		this.free = 0;                // сдвинут: x, y от привязки
		this.ax = ax;
		this.ay = ay;
		this.x = 0;
		this.y = 0;
		this.scale = 1;
		this.opacity = 1;
		this.mode = MODE_NONE;
		this.tx = 0;                  // ctx.translate (tx, ty) и scale (s) на время отрисовки
		this.ty = 0;
		this.s = 1;
		this.alpha = 1;
		this.saved = false;
		this.convert = null;          // [ширина, высота] окна: место сохранено по правилу 2026-11-28 — перевести (from_center)
	}

	Element.prototype.visible = function () { return true; };

	/* Насколько элемент сам себя сейчас поднимает (рисует выше своего места): полоски, миникарта, приветствие */
	Element.prototype.shift = function () { return 0; };

	Element.prototype.resolve = function () {

		var b = this.box;
		this.rect (b);
		if (!this.custom) {

			this.mode = MODE_NONE;
			this.tx = 0;
			this.ty = 0;
			this.s = 1;
			this.alpha = 1;
			return;
		}
		var s = this.scale;
		var w = b.width * s, h = b.height * s;
		var left = b.left + this.ax * (b.width - w);
		var top  = b.top + this.ay * (b.height - h);
		if (this.free) {

			if (this.convert !== null && w > 0 && h > 0) this.from_center (w, h);
			left = Math.round (this.ax * canw + this.x - this.ax * w);
			top  = Math.round (this.ay * canh + this.y - this.ay * h);
		}
		left = Math.max (0, Math.min (left, canw - w));
		top  = Math.max (0, Math.min (top, canh - h));
		this.s = s;
		this.tx = left - b.left * s;
		this.ty = top - b.top * s;
		this.alpha = this.opacity;
		if (this.opacity === 0) this.mode = MODE_HIDDEN;
		else if (s !== 1 || Math.abs (this.tx) > EPS || Math.abs (this.ty) > EPS) this.mode = MODE_MOVE;
		else this.mode = (this.opacity < 1) ? MODE_ALPHA : MODE_NONE;
	};

	/* Место сохранено по правилу 2026-11-28 (ax, ay — доля экрана, x, y — сдвиг от неё; convert — окно, при котором
	   расставляли): где элемент стоял при том окне (без подъёма, в пределах окна), там и остаётся, а привязка — к ближайшей
	   трети, как при отпускании (anchor). w, h — его размер сейчас (при загрузке скрипта элементов ещё нет) */
	Element.prototype.from_center = function (w, h) {

		var W = this.convert[0], H = this.convert[1];
		this.convert = null;
		var left = Math.max (0, Math.min (this.ax * W + this.x - this.ax * w, W - w));
		var top  = Math.max (0, Math.min (this.ay * H + this.y - this.ay * h, H - h));
		this.ax = third ((left + w / 2) / W);
		this.ay = third ((top + h / 2) / H);
		this.x = Math.round (left + w * this.ax - W * this.ax);
		this.y = Math.round (top + this.ay * h - H * this.ay);
		converted = true;
	};

	/* Где элемент сейчас на экране */
	Element.prototype.screen_rect = function (r) {

		var b = this.box;
		r.left = this.tx + b.left * this.s;
		r.top = this.ty + (b.top + this.shift ()) * this.s;
		r.width = b.width * this.s;
		r.height = b.height * this.s;
	};

	/* Его родное место — при нынешнем размере */
	Element.prototype.default_rect = function (r) {

		var b = this.box;
		var s = this.custom ? this.scale : 1;
		r.width = b.width * s;
		r.height = b.height * s;
		r.left = b.left + this.def_ax * (b.width - r.width);
		r.top = b.top + this.def_ay * (b.height - r.height) + this.shift () * s;
	};

	/* Игрок начал менять: размер и прозрачность — от родных */
	Element.prototype.touch = function () {

		if (this.custom) return;
		this.custom = 1;
		this.free = 0;
		this.ax = this.def_ax;
		this.ay = this.def_ay;
		this.x = 0;
		this.y = 0;
		this.scale = 1;
		this.opacity = 1;
	};

	Element.prototype.reset = function () {

		this.convert = null;
		this.custom = 0;
		this.free = 0;
		this.ax = this.def_ax;
		this.ay = this.def_ay;
		this.x = 0;
		this.y = 0;
		this.scale = 1;
		this.opacity = 1;
	};

	/* Стоит на своём месте, родного размера и непрозрачный — значит, как не трогали */
	Element.prototype.normalize = function () {

		if (this.custom && !this.free && this.scale === 1 && this.opacity === 1) this.reset ();
	};

	/* Поставить левый верхний угол в (left, top): рядом с родным местом (< 0.5 px) — родное */
	Element.prototype.move_to = function (left, top) {

		var d = { left : 0, top : 0, width : 0, height : 0 };
		this.convert = null;   // ставит игрок — переводить нечего
		this.touch ();
		this.default_rect (d);
		if (Math.abs (left - d.left) < 0.5 && Math.abs (top - d.top) < 0.5) {

			this.free = 0;
			this.ax = this.def_ax;
			this.ay = this.def_ay;
			this.x = 0;
			this.y = 0;
		} else {

			this.free = 1;
			this.x = left + this.ax * d.width - this.ax * canw;
			this.y = top - this.shift () * this.scale + d.height * this.ay - this.ay * canh;   // место — без подъёма
		}
		this.normalize ();
	};

	/* Отпустили — привязать к ближайшей трети экрана (по центру элемента) */
	Element.prototype.anchor = function () {

		if (!this.custom || !this.free) return;
		var r = { left : 0, top : 0, width : 0, height : 0 };
		this.screen_rect (r);
		this.ax = third ((r.left + r.width / 2) / canw);
		this.ay = third ((r.top + r.height / 2) / canh);
		var top = r.top - this.shift () * this.s;   // место — без подъёма
		if (this.ay === 1 && top + r.height > canh) this.ay = 0.5;
		this.x = r.left + r.width * this.ax - canw * this.ax;
		this.y = top + this.ay * r.height - canh * this.ay;
	};

	Element.prototype.entry = function () {

		if (!this.custom) return undefined;
		return [this.ax, this.ay, this.free ? Math.round (this.x) : null, this.free ? Math.round (this.y) : null,
		        round2 (this.scale), round2 (this.opacity)];
	};

	Element.prototype.apply = function (e, from_window) {

		this.reset ();
		if (!valid_entry (e)) return;
		var free = finite (e[2]) ? 1 : 0;
		this.custom = 1;
		this.free = free;
		// from_window — сохранено по правилу 2026-11-28 (окно раскладки, a): сдвинутый — доля экрана как есть, в треть его
		// переведёт resolve (from_center), когда будет известен размер элемента
		var conv = free === 1 && from_window !== undefined;
		this.ax = conv ? unit (e[0]) : third (e[0]);
		this.ay = conv ? unit (e[1]) : third (e[1]);
		this.convert = conv ? from_window : null;
		this.x = free ? e[2] : 0;
		this.y = free ? e[3] : 0;
		this.scale = round2 (clamp_scale (e[4]));
		this.opacity = round2 (clamp_alpha (e[5]));
		this.normalize ();
	};

	function valid_entry (e) {

		if (!Array.isArray (e) || e.length !== 6) return false;
		if (!finite (e[0]) || !finite (e[1]) || !finite (e[4]) || !finite (e[5])) return false;
		var free = finite (e[2]);
		if (free !== finite (e[3])) return false;
		if (!free && (e[2] !== null && e[2] !== undefined || e[3] !== null && e[3] !== undefined)) return false;
		if (free && (Math.abs (e[2]) > MAX_OFFSET || Math.abs (e[3]) > MAX_OFFSET)) return false;
		return true;
	}

	/* ---------- Где элементы стоят сами по себе (раскладка game.update) ---------- */

	function set (r, left, top, width, height) { r.left = left; r.top = top; r.width = width; r.height = height; }

	function ldb_left () { return canw - game.leaderboard.img.width - 10; }

	function sprite_w (id) { var s = sprite[id]; return (s && s[0]) ? s[0].width : 0; }
	function sprite_h (id) { var s = sprite[id]; return (s && s[0]) ? s[0].height : 0; }

	function rect_leaderboard (r) {

		var img = game.leaderboard.img;
		set (r, ldb_left (), 5, img.width, img.height);
	}

	// FPS, позиция, счётчик построек — под лидербордом, по правому краю (draw_info_lines)
	function rect_stats (r) { set (r, canw - 10 - 170, 5 + 259, 170, 93); }

	function rect_clock (r) {

		var w = sprite_w (SPRITE.CLOCK), h = sprite_h (SPRITE.CLOCK);
		set (r, ldb_left () - w - 85, 10, w, h);
	}

	// книга рецептов, квесты, настройки, звук, маркет — колонкой слева от лидерборда
	function rect_buttons (r) {

		var lx = ldb_left ();
		var rh = sprite_h (SPRITE.RECIPE_BUTTON), oh = sprite_h (SPRITE.OPTION_BUTTON);
		var sh = sprite_h (SPRITE.SOUND_BUTTON_OFF), mh = sprite_h (SPRITE.MARKET_BUTTON);
		var left = Math.min (lx - sprite_w (SPRITE.RECIPE_BUTTON) - 10, lx - sprite_w (SPRITE.QUEST_BUTTON) - 20,
		                     lx - sprite_w (SPRITE.OPTION_BUTTON) - 20, lx - sprite_w (SPRITE.MARKET_BUTTON) - 20);
		var options_y = 10 + rh + 5 + oh + 18;
		var audio_y = options_y + sh;
		var bottom = (game.show_market === 1) ? audio_y + mh + mh : audio_y + sh;
		set (r, left, 10, lx - 10 - left, bottom - 10);
	}

	// значки автоеды / авто-крафта / авто-разбора и наблюдателей (draw_status)
	function rect_status (r) { set (r, ldb_left () - 148, 92, 64, 346); }

	// миникарта: место — у правого нижнего угла, подъём — над инвентарём (draw_minimap: −120, без инвентаря −50)
	function rect_minimap (r) { set (r, canw - 3 - 193, canh - 3 - 193, 193, 193); }

	// полоски — по центру снизу (draw_gauges: translate ((canw − 950) / 2) поверх своего x = 5), подъём — gauges_offset
	function rect_gauges (r) {

		var img = game.gauges.img;
		set (r, (canw - 950 * scale) / 2 + 5, canh - img.height - 5, img.width, img.height);
	}

	function rect_inventory (r) {

		var inv = user.inv.can_select;
		var bw = (inv.length > 0) ? inv[0].info.width : 60;
		var n = Math.max (1, user.inv.max);
		set (r, Math.floor ((canw - (bw + 5) * n) / 2), canh - bw - 10, (bw + 5) * n - 5, bw);
	}

	// кнопки крафта: столбцы по 4 сверху слева (update_craft_buttons)
	function rect_crafting (r) {

		var craft = user.craft.can_craft;
		var n = craft.length;
		var bw = (n > 0) ? craft[0].info.width : 60, bh = (n > 0) ? craft[0].info.height : 60;
		var rows = Math.max (1, Math.min (4, n)), cols = Math.max (1, Math.ceil (n / 4));
		set (r, 10, 10, cols * (bw + 10) - 10, rows * (bh + 10) - 10);
	}

	// задержки оружия, шлема, стройки, тотема — слева над полосками (как у оригинала)
	function rect_cooldowns (r) { set (r, 6, canh - 340, 62, 250); }

	// надписи сервера (инвентарь полон и т. п.) — сверху по центру (draw_alert)
	function rect_messages (r) { set (r, (canw - 600) / 2, 50, 600, 50); }

	// приветствие — у левого нижнего угла, подъём над инвентарём −95 (draw_welcome_message)
	function rect_welcome (r) {

		var m = user.welcome.message;
		var w = (m !== undefined) ? m.width : 280, h = (m !== undefined) ? m.height : 64;
		set (r, 0, canh - h, w, h);
	}

	var E = {
		leaderboard : new Element ("leaderboard", "Leaderboard",     1,   0, rect_leaderboard),
		stats       : new Element ("stats",       "FPS & Position",  1,   0, rect_stats),
		clock       : new Element ("clock",       "Clock",           1,   0, rect_clock),
		buttons     : new Element ("buttons",     "Menu",            1,   0, rect_buttons),
		status      : new Element ("status",      "Status Icons",    1,   0, rect_status),
		minimap     : new Element ("minimap",     "Minimap",         1,   1, rect_minimap),
		gauges      : new Element ("gauges",      "Gauges",          0.5, 1, rect_gauges),
		inventory   : new Element ("inventory",   "Inventory",       0.5, 1, rect_inventory),
		crafting    : new Element ("crafting",    "Crafting",        0,   0, rect_crafting),
		cooldowns   : new Element ("cooldowns",   "Cooldowns",       0,   1, rect_cooldowns),
		messages    : new Element ("messages",    "Server Messages", 0.5, 0, rect_messages),
		welcome     : new Element ("welcome",     "Welcome Message", 0,   1, rect_welcome),
	};
	var LIST = [E.leaderboard, E.stats, E.clock, E.buttons, E.status, E.minimap, E.gauges, E.inventory, E.crafting,
	            E.cooldowns, E.messages, E.welcome];

	E.stats.visible = function () {

		var s = game.settings;
		return !!(s.get ("show_fps") || s.get ("show_position") || s.get ("show_buildings"));
	};
	E.clock.visible = function () { return game.show_clock === 1; };
	E.welcome.visible = function () { return user.welcome.message !== undefined; };
	E.gauges.shift = function () { return gauges_offset (); };
	E.minimap.shift = function () { return (user.inv.can_select.length > 0) ? -120 * scale : -50 * scale; };
	E.welcome.shift = function () { return (user.inv.can_select.length > 0) ? -95 : 0; };

	/* ---------- Отрисовка и мышь ---------- */

	// Прозрачность элемента умножается на всё, что он сам ставит в ctx.globalAlpha (у оригинала — вручную в каждой
	// функции отрисовки, у нас — один раз на ctx)
	var alpha_base = 1, alpha_ready = false;

	function install_alpha () {

		if (alpha_ready) return;
		alpha_ready = true;
		var d = Object.getOwnPropertyDescriptor (CanvasRenderingContext2D.prototype, "globalAlpha");
		if (!d || !d.get || !d.set) return;
		Object.defineProperty (ctx, "globalAlpha", {
			configurable : true,
			get : function () {
				var v = d.get.call (this);
				return (alpha_base > 0 && alpha_base !== 1) ? v / alpha_base : v;
			},
			set : function (v) { d.set.call (this, v * alpha_base); },
		});
	}

	/* true — рисовать (и потом HUD.end), false — спрятан. always — рисовать и спрятанный (невидимо: таймеры и надписи
	   идут дальше); alpha — своя прозрачность (спрятанное меню: кнопка настроек на 0.35) */
	function begin (el, always, alpha) {

		el.saved = false;
		if (el.mode === MODE_NONE && alpha === undefined) return true;
		if (el.mode === MODE_HIDDEN && !always) return false;
		install_alpha ();
		ctx.save ();
		el.saved = true;
		if (el.mode === MODE_MOVE || el.mode === MODE_HIDDEN) {

			ctx.translate (el.tx, el.ty);
			if (el.s !== 1) ctx.scale (el.s, el.s);
		}
		alpha_base = (alpha !== undefined) ? alpha : el.alpha;
		ctx.globalAlpha = 1;
		return true;
	}

	function end (el) {

		if (!el.saved) return;
		el.saved = false;
		alpha_base = 1;
		ctx.restore ();
	}

	/* Мышь в координаты элемента (кнопки внутри него). null — спрятан, не кликается */
	var mapped = { x : 0, y : 0 };
	function map (el, pos, always) {

		if (el.mode === MODE_NONE || el.mode === MODE_ALPHA) return pos;
		if (el.mode === MODE_HIDDEN && !always) return null;
		mapped.x = (pos.x - el.tx) / el.s;
		mapped.y = (pos.y - el.ty) / el.s;
		return mapped;
	}

	function screen_x (el, x) { return (!el || el.mode < MODE_MOVE) ? x : el.tx + x * el.s; }
	function screen_y (el, y) { return (!el || el.mode < MODE_MOVE) ? y : el.ty + y * el.s; }

	function hidden (el) { return el.mode === MODE_HIDDEN; }

	var converted = false;   // from_center перевёл раскладку 2026-11-28 в треть — сохранить
	function resolve () {

		for (var i = 0 ; i < LIST.length ; i++) LIST[i].resolve ();
		if (converted) { converted = false; save (); }
	}

	/* Размер элемента поменялся (сменился рецепт, рюкзак…) */
	function refresh (el) { el.resolve (); if (converted) { converted = false; save (); } }

	/* ---------- Хранение ---------- */

	function storage () { try { return window.localStorage; } catch (e) { return undefined; } }

	function data () {

		var w = {}, a;
		for (var i = 0 ; i < LIST.length ; i++) {

			var e = LIST[i].entry ();
			if (e !== undefined) w[LIST[i].name] = e;
			if (LIST[i].convert !== null) a = LIST[i].convert;
		}
		var out = { v : VERSION, s : snap, w : w };
		// ещё не переведено (from_center: сохранили раньше, чем элементы появились в игре) — окно раскладки 2026-11-28
		// остаётся. Перевод при том же окне повторно ничего не меняет — формула места у обоих правил одна
		if (a !== undefined) out.a = a.slice ();
		return out;
	}

	function sanitize (d) {

		if (!d || typeof d !== "object" || Array.isArray (d) || d.v !== VERSION) return undefined;
		var w = {};
		if (d.w && typeof d.w === "object" && !Array.isArray (d.w)) {

			for (var i = 0 ; i < LIST.length ; i++) {

				var e = d.w[LIST[i].name];
				if (valid_entry (e)) w[LIST[i].name] = e.slice ();
			}
		}
		var out = { v : VERSION, s : (d.s === 0) ? 0 : 1, w : w };
		// a — окно, при котором расставляли (так сохраняла только сборка 2026-11-28: по ширине — от центра экрана) — перевести
		if (Array.isArray (d.a) && d.a.length === 2 && finite (d.a[0]) && finite (d.a[1]) && d.a[0] >= 100 && d.a[1] >= 100 &&
		    d.a[0] <= 20000 && d.a[1] <= 20000) out.a = [Math.round (d.a[0]), Math.round (d.a[1])];
		return out;
	}

	function apply_all (d) {

		snap = (d !== undefined) ? d.s : 1;
		var a = (d !== undefined) ? d.a : undefined;
		for (var i = 0 ; i < LIST.length ; i++) LIST[i].apply ((d !== undefined) ? d.w[LIST[i].name] : undefined, a);
	}

	function save () {

		var st = storage ();
		if (!st) return;
		try { st.setItem (KEY, JSON.stringify (data ())); } catch (e) {}
	}

	function load () {

		var st = storage (), d;
		if (!st) return undefined;
		try {

			var text = st.getItem (KEY);
			d = (typeof text === "string") ? sanitize (JSON.parse (text)) : undefined;
		} catch (e) { d = undefined; }
		return d;
	}

	function in_game () { return typeof game !== "undefined" && game.is_run === true; }

	/* Из бэкапа: заменить весь HUD */
	function restore (d) {

		var s = sanitize (d);
		if (s === undefined) return false;
		apply_all (s);
		save ();
		if (in_game ()) { resolve (); game.update (); }
		return true;
	}

	/* Вернуть всё как было */
	function clear () {

		var st = storage ();
		if (st) try { st.removeItem (KEY); } catch (e) {}
		apply_all (undefined);
		if (in_game ()) { resolve (); game.update (); }
	}

	function any_custom () {

		for (var i = 0 ; i < LIST.length ; i++) if (LIST[i].custom) return true;
		return false;
	}

	function set_scale (el, v) {

		el.touch ();
		el.scale = round2 (clamp_scale (v));
		el.normalize ();
		el.resolve ();
	}

	function set_opacity (el, v) {

		el.touch ();
		el.opacity = round2 (clamp_alpha (v));
		el.normalize ();
		el.resolve ();
	}

	function reset_one (el) { el.reset (); el.resolve (); }

	function reset_all () { for (var i = 0 ; i < LIST.length ; i++) LIST[i].reset (); resolve (); }

	apply_all (load ());

	/* ---------- Редактор (#hud_editor): рамка над каждым элементом, панель SELECTED ---------- */

	var ESC = 27, LEFT = 37, UP = 38, RIGHT = 39, DOWN = 40;
	var DRAG_NONE = 0, DRAG_MOVE = 1, DRAG_SCALE = 2, DRAG_PANEL = 3, DRAG_BAR = 4;
	var SNAP_DIST = 8, SNAP_MARGIN = 10, WHEEL_STEP = 0.05, STEPS = 20, LABEL_INSIDE = 28;
	var ERROR_MS = 2500, ARMED_MS = 3500;
	var ed = {
		open : false, made : false, frames : [], selected : undefined, mode : DRAG_NONE, frame : undefined, bar : undefined,
		sx : 0, sy : 0, left0 : 0, top0 : 0, scale0 : 1, w0 : 1, h0 : 1, px : 0, py : 0, cw : 0, ch : 0, keys : [],
		error_timer : 0, reset_timer : 0,
	};
	var R = { left : 0, top : 0, width : 0, height : 0 }, D = { left : 0, top : 0, width : 0, height : 0 };

	function $ (id) { return document.getElementById (id); }

	function Bar (id, fill, knob, min, max, change) {

		this.el = $ (id);
		this.fill = $ (fill);
		this.knob = $ (knob);
		this.min = min;
		this.max = max;
		this.change = change;
	}

	Bar.prototype.has = function (t) { return t === this.el || t === this.fill || t === this.knob; };

	Bar.prototype.refresh = function (v) {

		if (v === undefined) {

			this.el.className = "hud_editor_bar hud_editor_disabled";
			this.fill.style.width = "0%";
			this.knob.style.left = "0%";
			return;
		}
		var p = Math.round ((v - this.min) / (this.max - this.min) * 100) + "%";
		this.el.className = "hud_editor_bar";
		this.fill.style.width = p;
		this.knob.style.left = p;
	};

	Bar.prototype.pick = function (client_x) {

		var b = this.el.getBoundingClientRect ();
		if (b.width <= 0) return;
		var t = Math.min (1, Math.max (0, (client_x - b.left) / b.width));
		this.change (this.min + (this.max - this.min) * t);
	};

	function stop (e) { e.stopPropagation (); }

	function make () {

		if (ed.made) return;
		ed.made = true;
		ed.root = $ ("hud_editor");
		ed.panel = $ ("hud_editor_panel");
		ed.title = $ ("hud_editor_title");
		ed.name = $ ("hud_editor_name");
		ed.scale_bar = new Bar ("hud_editor_scale_bar", "hud_editor_scale_fill", "hud_editor_scale_knob",
		                        MIN_SCALE, MAX_SCALE, bar_scale);
		ed.scale_val = $ ("hud_editor_scale");
		ed.opacity_bar = new Bar ("hud_editor_opacity_bar", "hud_editor_opacity_fill", "hud_editor_opacity_knob",
		                          0, 1, bar_opacity);
		ed.opacity_val = $ ("hud_editor_opacity");
		ed.snap_img = $ ("hud_editor_snap_ing");
		ed.reset = $ ("hud_editor_reset");
		ed.guide_x = $ ("hud_editor_guide_x");
		ed.guide_y = $ ("hud_editor_guide_y");
		$ ("hud_editor_done").addEventListener ("click", close, false);
		$ ("hud_editor_reset_all").addEventListener ("click", editor_reset_all, false);
		$ ("hud_editor_snap").addEventListener ("click", toggle_snap, false);
		ed.reset.addEventListener ("click", editor_reset_one, false);
		for (var i = 0 ; i < LIST.length ; i++) {

			var el = LIST[i];
			var div = document.createElement ("div");
			div.className = "hud_editor_frame";
			var label = document.createElement ("div");
			label.className = "hud_editor_label";
			label.appendChild (document.createTextNode (el.label));
			var handle = document.createElement ("div");
			handle.className = "hud_editor_handle";
			div.appendChild (label);
			div.appendChild (handle);
			ed.root.insertBefore (div, ed.panel);
			ed.frames.push ({ el : el, div : div, handle : handle, state : -1, shown : 1, x : undefined, y : undefined,
			                  w : undefined, h : undefined });
		}
	}

	function bar_scale (v) {

		if (ed.selected === undefined) return;
		set_scale (ed.selected, Math.round (STEPS * v) / STEPS);
		update_panel ();
		sync ();
	}

	function bar_opacity (v) {

		if (ed.selected === undefined) return;
		set_opacity (ed.selected, Math.round (v * STEPS) / STEPS);
		update_panel ();
		sync ();
	}

	function toggle_snap () {

		snap = (snap === 1) ? 0 : 1;
		save ();
		show_snap ();
	}

	function show_snap () { ed.snap_img.style.display = (snap === 1) ? "inline-block" : "none"; }

	function hide_guides () { ed.guide_x.style.display = "none"; ed.guide_y.style.display = "none"; }

	/* Привязка одной оси: к своему родному месту (без направляющей), к краю (отступ 10), к центру, к другому краю */
	function snap_axis (pos, size, total, limit, home, guide, prop) {

		guide.style.display = "none";
		if (Math.abs (pos - home) < SNAP_DIST) return home;
		var center = total / 2, best = pos, at = -1, dist = SNAP_DIST;
		if (Math.abs (pos - SNAP_MARGIN) < dist) {

			dist = Math.abs (pos - SNAP_MARGIN);
			best = SNAP_MARGIN;
			at = SNAP_MARGIN;
		}
		if (Math.abs (pos + size / 2 - center) < dist) {

			dist = Math.abs (pos + size / 2 - center);
			best = center - size / 2;
			at = center;
		}
		if (Math.abs (pos + size - (limit - SNAP_MARGIN)) < dist) {

			best = limit - SNAP_MARGIN - size;
			at = limit - SNAP_MARGIN;
		}
		if (at !== -1) {

			guide.style[prop] = Math.round (at) + "px";
			guide.style.display = "block";
		}
		return best;
	}

	function move (el, left, top, with_snap) {

		el.screen_rect (R);
		if (with_snap) {

			el.default_rect (D);
			left = snap_axis (left, R.width, canw, canw, D.left, ed.guide_x, "left");
			top = snap_axis (top, R.height, canh, canh, D.top, ed.guide_y, "top");
		} else hide_guides ();
		left = Math.max (0, Math.min (left, canw - R.width));
		top = Math.max (0, Math.min (top, canh - R.height));
		el.move_to (left, top);
		el.resolve ();
	}

	/* Кнопки крафта и инвентаря: раскладка и подсказки — заново */
	function after_change (el) {

		if (in_game () && (el === E.crafting || el === E.inventory)) game.update ();
	}

	function select (el) { ed.selected = el; update_panel (); }

	function update_panel () {

		var el = ed.selected;
		if (el === undefined) {

			ed.name.textContent = "Click an element of your screen";
			ed.name.className = "hud_editor_name hud_editor_none";
			ed.scale_val.textContent = "-";
			ed.opacity_val.textContent = "-";
			ed.scale_bar.refresh (undefined);
			ed.opacity_bar.refresh (undefined);
			ed.reset.className = "quit hud_editor_disabled";
			return;
		}
		ed.name.textContent = (el.custom && el.opacity === 0) ? el.label + " (hidden)" : el.label;
		ed.name.className = "hud_editor_name";
		ed.scale_val.textContent = Math.round (100 * el.scale) + "%";
		ed.opacity_val.textContent = Math.round (el.opacity * 100) + "%";
		ed.scale_bar.refresh (el.scale);
		ed.opacity_bar.refresh (el.opacity);
		ed.reset.className = el.custom ? "quit" : "quit hud_editor_disabled";
	}

	function frame_of (t) {

		for (var i = 0 ; i < ed.frames.length ; i++)
			if (t === ed.frames[i].div || t === ed.frames[i].handle) return ed.frames[i];
		return undefined;
	}

	function in_panel (t) {

		for (var n = t ; n !== null && n !== undefined ; n = n.parentNode) if (n === ed.panel) return true;
		return false;
	}

	function begin_drag (e, mode) { ed.mode = mode; ed.sx = e.clientX; ed.sy = e.clientY; }

	function end_drag () {

		var mode = ed.mode;
		var el = (ed.frame !== undefined) ? ed.frame.el : ed.selected;
		ed.mode = DRAG_NONE;
		ed.frame = undefined;
		ed.bar = undefined;
		if (ed.made) hide_guides ();
		if (el === undefined) return;
		if (mode === DRAG_MOVE) el.anchor ();
		if (mode === DRAG_MOVE || mode === DRAG_SCALE || mode === DRAG_BAR) {

			el.resolve ();
			after_change (el);
			save ();
			update_panel ();
		}
	}

	function on_down (e) {

		stop (e);
		if (ed.mode !== DRAG_NONE) { end_drag (); sync (); }
		if (e.which !== 1) return;
		var t = e.target;
		if (in_panel (t)) {

			if (t === ed.title) {

				e.preventDefault ();
				ed.left0 = ed.px;
				ed.top0 = ed.py;
				begin_drag (e, DRAG_PANEL);
			} else if (ed.selected !== undefined) {

				var bar = ed.scale_bar.has (t) ? ed.scale_bar : ed.opacity_bar.has (t) ? ed.opacity_bar : undefined;
				if (bar !== undefined) {

					e.preventDefault ();
					ed.bar = bar;
					begin_drag (e, DRAG_BAR);
					bar.pick (e.clientX);
				}
			}
			return;
		}
		e.preventDefault ();
		var f = frame_of (t);
		if (f === undefined) { select (undefined); sync (); return; }
		var el = f.el;
		select (el);
		ed.frame = f;
		el.screen_rect (R);
		ed.left0 = R.left;
		ed.top0 = R.top;
		if (t === f.handle) {

			ed.scale0 = el.scale;
			ed.w0 = Math.max (1, R.width);
			ed.h0 = Math.max (1, R.height);
			begin_drag (e, DRAG_SCALE);
		} else begin_drag (e, DRAG_MOVE);
		sync ();
	}

	function on_move (e) {

		stop (e);
		if (ed.mode === DRAG_NONE) return;
		if (e.buttons === 0) { on_up (e); return; }
		var dx = e.clientX - ed.sx, dy = e.clientY - ed.sy;
		switch (ed.mode) {

			case DRAG_MOVE:
				move (ed.frame.el, ed.left0 + dx, ed.top0 + dy, snap === 1);
				break;

			case DRAG_SCALE: {

				// тянут угол от привязанного края: от левого — вправо больше, от центра — вдвое, от правого — влево
				var el = ed.frame.el;
				var kx = (el.ax === 1) ? -1 : (el.ax === 0) ? 1 : 2;
				var ky = (el.ay === 1) ? -1 : (el.ay === 0) ? 1 : 2;
				var rx = (ed.w0 + kx * dx) / ed.w0, ry = (ed.h0 + ky * dy) / ed.h0;
				var r = (Math.abs (ry - 1) < Math.abs (rx - 1)) ? rx : ry;
				set_scale (el, Math.round (ed.scale0 * r * STEPS) / STEPS);
				update_panel ();
				break;
			}

			case DRAG_PANEL:
				ed.px = ed.left0 + dx;
				ed.py = ed.top0 + dy;
				place_panel ();
				break;

			case DRAG_BAR:
				ed.bar.pick (e.clientX);
				break;
		}
		sync ();
	}

	function on_up (e) { stop (e); end_drag (); sync (); }

	function on_wheel (e) {

		stop (e);
		e.preventDefault ();
		var f = frame_of (e.target);
		if (f === undefined) return;
		var el = f.el;
		select (el);
		var step = (e.deltaY < 0) ? WHEEL_STEP : -WHEEL_STEP;
		set_scale (el, Math.round ((el.scale + step) * STEPS) / STEPS);
		save ();
		after_change (el);
		update_panel ();
		sync ();
	}

	function on_context (e) { stop (e); e.preventDefault (); }

	/* Стрелки двигают выбранный на 1 px (с Shift — на 10), ESC закрывает. Остальные клавиши — игре (можно ходить) */
	function on_key_down (e) {

		var code = e.keyCode, t = e.target;
		if (t && (t.tagName === "INPUT" || t.tagName === "TEXTAREA")) return;
		if (code === ESC) {

			e.preventDefault ();
			e.stopPropagation ();
			close ();
			return;
		}
		var dx = 0, dy = 0;
		switch (code) {

			case LEFT: dx = -1; break;
			case RIGHT: dx = 1; break;
			case UP: dy = -1; break;
			case DOWN: dy = 1; break;
			default: return;
		}
		if (e.repeat === true && ed.keys[code] !== 1) return;
		if (ed.keys[code] !== 1 && ed.selected === undefined) return;
		e.preventDefault ();
		e.stopPropagation ();
		ed.keys[code] = 1;
		if (ed.selected === undefined) return;
		var el = ed.selected, step = (e.shiftKey === true) ? 10 : 1;
		el.screen_rect (R);
		move (el, R.left + step * dx, R.top + dy * step, false);
		el.anchor ();
		el.resolve ();
		save ();
		after_change (el);
		update_panel ();
		sync ();
	}

	function on_key_up (e) {

		if (ed.keys[e.keyCode] !== 1) return;
		ed.keys[e.keyCode] = 0;
		e.stopPropagation ();
	}

	function listeners (fn) {

		ed.root[fn] ("mousedown", on_down, false);
		ed.root[fn] ("mousemove", on_move, false);
		ed.root[fn] ("mouseup", on_up, false);
		ed.root[fn] ("wheel", on_wheel, false);
		ed.root[fn] ("click", stop, false);
		ed.root[fn] ("contextmenu", on_context, false);
		window[fn] ("keydown", on_key_down, true);
		window[fn] ("keyup", on_key_up, true);
	}

	function place_panel () {

		ed.cw = canw;
		ed.ch = canh;
		ed.px = Math.max (0, Math.min (ed.px, canw - ed.panel.offsetWidth));
		ed.py = Math.max (30, Math.min (ed.py, canh - ed.panel.offsetHeight));
		ed.panel.style.left = ed.px + "px";
		ed.panel.style.top = ed.py + "px";
	}

	function center_panel () {

		ed.px = Math.max (0, Math.floor ((canw - ed.panel.offsetWidth) / 2));
		ed.py = Math.max (30, Math.floor ((canh - ed.panel.offsetHeight) / 2));
		place_panel ();
	}

	/* Рамки — по месту элементов (каждый кадр, пока открыт): большие ниже маленьких, чтобы до маленьких дотянуться */
	function sync () {

		if (!ed.open) return;
		if (ed.cw !== canw || ed.ch !== canh) place_panel ();
		var restack = false;
		for (var i = 0 ; i < ed.frames.length ; i++) {

			var f = ed.frames[i], el = f.el;
			var shown = el.visible () ? 1 : 0;
			if (f.shown !== shown) {

				f.shown = shown;
				f.div.style.display = shown ? "" : "none";
				if (!shown && ed.selected === el) select (undefined);
			}
			if (!shown) continue;
			el.screen_rect (R);
			var x = Math.round (R.left), y = Math.round (R.top);
			var w = Math.max (8, Math.round (R.width)), h = Math.max (8, Math.round (R.height));
			if (f.x !== x || f.y !== y) {

				f.x = x;
				f.y = y;
				f.div.style.left = x + "px";
				f.div.style.top = y + "px";
			}
			if (f.w !== w || f.h !== h) {

				f.w = w;
				f.h = h;
				f.div.style.width = w + "px";
				f.div.style.height = h + "px";
				restack = true;
			}
			var state = (el === ed.selected ? 1 : 0) | (ed.frame === f && ed.mode === DRAG_MOVE ? 2 : 0) |
			            (el.custom && el.opacity === 0 ? 4 : 0) | (y < LABEL_INSIDE ? 8 : 0) |
			            (el.ax === 1 ? 16 : 0) | (el.ay === 1 ? 32 : 0);
			if (state !== f.state) {

				f.state = state;
				var c = "hud_editor_frame";
				if (state & 1) c += " hud_editor_selected";
				if (state & 2) c += " hud_editor_dragging";
				if (state & 4) c += " hud_editor_hidden";
				if (state & 8) c += " hud_editor_inside";
				if (state & 16) c += " hud_editor_handle_left";
				if (state & 32) c += " hud_editor_handle_top";
				f.div.className = c;
			}
		}
		if (restack) {

			var list = ed.frames.slice ();
			list.sort (function (a, b) { return b.w * b.h - a.w * a.h; });
			for (var j = 0 ; j < list.length ; j++) ed.root.insertBefore (list[j].div, ed.panel);
		}
	}

	function can_edit () { return in_game () && !(user.reconnect && user.reconnect.enabled); }

	function open () {

		if (ed.open || !can_edit ()) return;
		make ();
		ed.open = true;
		ed.root.style.display = "block";
		listeners ("addEventListener");
		resolve ();
		select (undefined);
		show_snap ();
		hide_guides ();
		center_panel ();
		sync ();
	}

	function close () {

		if (!ed.open) return;
		end_drag ();
		ed.open = false;
		listeners ("removeEventListener");
		ed.keys.length = 0;
		ed.root.style.display = "none";
		save ();
		update_reset_row ();
	}

	function editor_reset_one () {

		if (ed.selected === undefined) return;
		reset_one (ed.selected);
		save ();
		after_change (ed.selected);
		update_panel ();
		sync ();
	}

	function editor_reset_all () {

		reset_all ();
		save ();
		if (in_game ()) game.update ();
		update_panel ();
		sync ();
	}

	/* ---------- Окно настроек: HUD Editor (OPEN) и Reset HUD (дважды) ---------- */

	function update_reset_row () {

		var row = $ ("hud_reset_row");
		if (row) row.style.display = any_custom () ? "" : "none";
	}

	function hide_error () {

		clearTimeout (ed.error_timer);
		ed.error_timer = 0;
		var err = $ ("hud_open_error");
		if (err) err.style.display = "none";
	}

	function disarm () {

		clearTimeout (ed.reset_timer);
		ed.reset_timer = 0;
		var b = $ ("hud_reset");
		if (b) { b.textContent = "RESET"; b.className = "option_pill hud_option_wide"; }
	}

	function open_from_options () {

		if (!can_edit ()) {

			hide_error ();
			$ ("hud_open_error").style.display = "block";
			ed.error_timer = setTimeout (hide_error, ERROR_MS);
			return;
		}
		hide_error ();
		disarm ();
		if (game.options.open) game.options.quit ();
		open ();
	}

	function reset_from_options () {

		var b = $ ("hud_reset");
		if (ed.reset_timer === 0) {

			ed.reset_timer = setTimeout (disarm, ARMED_MS);
			b.textContent = "SURE?";
			b.className = "option_pill hud_option_wide option_armed";
			return;
		}
		disarm ();
		if (ed.open) close ();
		clear ();
		update_reset_row ();
	}

	function init_options () {

		var o = $ ("hud_open"), r = $ ("hud_reset");
		if (o) o.addEventListener ("mouseup", open_from_options, false);
		if (r) r.addEventListener ("mouseup", reset_from_options, false);
		update_reset_row ();
	}

	return {
		leaderboard : E.leaderboard, stats : E.stats, clock : E.clock, buttons : E.buttons, status : E.status,
		minimap : E.minimap, gauges : E.gauges, inventory : E.inventory, crafting : E.crafting, cooldowns : E.cooldowns,
		messages : E.messages, welcome : E.welcome, list : LIST, MENU_HIDDEN_ALPHA : MENU_HIDDEN_ALPHA,
		begin : begin, end : end, map : map, screen_x : screen_x, screen_y : screen_y, hidden : hidden,
		resolve : resolve, refresh : refresh, data : data, restore : restore, clear : clear, any_custom : any_custom,
		init_options : init_options, update_reset_row : update_reset_row, open : open, close : close,
		is_open : function () { return ed.open; }, sync : sync,
	};
}) ();
