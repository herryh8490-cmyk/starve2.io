/* The leaderboard of the menu: the best players of the account server for a
 * mode, a period, a ranking and a season. Shared by the game and its visual
 * preview. The names come from the players: they are only set with textContent. */
(function (global) {
	"use strict";
	// [what the account server is asked, name or pill, caption]; the icon of a
	// mode is img/leaderboard-mode-<mode>.png, the art of the old leaderboard
	var modes = [["total", "ALL MODES", "All modes"], ["normal", "NORMAL", "Normal"], ["forest", "FOREST", "Forest"], ["zombie", "ZOMBIE", "Zombies"], ["vampire", "VAMPIRE", "Vampires"]];
	var ranges = [["all", "ALL TIME", "the season"], ["week", "WEEK", "the last 7 days"], ["today", "TODAY", "the last 24 hours"]];
	var sorts = [["score", "SCORE"], ["kill", "KILLS"], ["time", "DAYS"]];
	// The titles of the columns: the total board adds up the season, the others keep the best runs
	var columns = { kill: ["Kills this season", "Most kills in a run"], time: ["Days survived this season", "Longest survival of a run, in days"], score: ["Season score", "Best score of a run"] };
	var TOP = 1000; // The account server keeps the first 1000 players of a board
	var instances = 0;
	var integers = new Intl.NumberFormat("en-US", { maximumFractionDigits: 0 }), tenths = new Intl.NumberFormat("en-US", { maximumFractionDigits: 1 });
	function number(value) { return Math.max(0, Number(value) || 0); }
	function format(value) { return integers.format(Math.round(number(value))); }
	function days(value) { return tenths.format(number(value)); }
	function plural(text, word) { return text + " " + word + (text === "1" ? "" : "s"); }
	function label(list, value) { return list.filter(function (item) { return item[0] === value; })[0]; }
	// The chosen names come in base64 (UTF-8), the default ones (Starver#1234) as they are
	function decodeName(name) {
		name = name === undefined || name === null ? "" : String(name);
		if (name.indexOf("Starver#") !== -1) return name;
		try { return decodeURIComponent(global.escape(global.atob(name))); } catch (error) { return name; }
	}
	// A line of a board: [date, name, mode, score, days, kills, season score, id]
	function parse(lines, levelOf) {
		var rows = [];
		(Array.isArray(lines) ? lines : []).forEach(function (line, index) {
			if (!Array.isArray(line)) return;
			var name = decodeName(line[1]) || "Starver";
			// id — номер нашего аккаунта (у строк досок оригинала — его hex-строка: с нашими не совпадает, «YOU» у них нет)
			rows.push({ rank: index + 1, name: name, key: name.toLowerCase(), id: line[7] !== undefined && line[7] !== null ? String(line[7]) : "",
				score: number(line[3]), time: number(line[4]), kills: number(line[5]),
				level: levelOf ? Math.max(1, Math.floor(number(levelOf(number(line[6]))))) : 0 });
		});
		return rows;
	}
	function create(root, options) {
		options = options || {};
		var assetBase = options.assetBase || "img/", uid = "starve-leaderboard-" + (++instances);
		function asset(name) { return options.resolveAsset ? options.resolveAsset(name) : assetBase + name; }
		function sprite(stem) {
			return '<span class="sl-sprite" aria-hidden="true"><img class="sl-sprite-out" src="' + asset(stem + '-out.png') + '" alt=""><img class="sl-sprite-in" src="' + asset(stem + '-in.png') + '" alt=""><img class="sl-sprite-click" src="' + asset(stem + '-click.png') + '" alt=""></span>';
		}
		function pills(kind, list) {
			return list.map(function (item) { return '<button type="button" class="sl-pill" data-' + kind + '="' + item[0] + '" aria-pressed="false">' + item[1] + '</button>'; }).join("");
		}
		function head(sort, text) { return '<span class="sl-cell sl-col-' + sort + '" role="columnheader" data-sort="' + sort + '">' + text + '</span>'; }
		function icon(mode) { return '<img class="sl-icon" src="' + asset("leaderboard-mode-" + mode + ".png") + '" alt="">'; }
		// A mode of the list: its icon, its name, the check of the settings
		function option(mode) {
			return '<button type="button" class="sl-option" role="option" data-mode="' + mode[0] + '" aria-selected="false" tabindex="-1"><span class="sl-art">' + icon(mode[0]) +
				'</span><b>' + mode[1] + '</b><img class="sl-check" src="' + asset("agree.png") + '" alt=""></button>';
		}
		var seasonCount = Math.max(1, Math.floor(number(options.seasons)) || 1);
		var maxAge = Number(options.maxAge) > 0 ? Number(options.maxAge) : 5 * 60 * 1000;
		// The board chosen, and the boards already asked: by season, mode, period and ranking
		var choice = { mode: "total", range: "all", sort: "score", season: seasonCount - 1 };
		var boards = {}, loading = {}, failed = {}, shown = { rows: [] }, previousFocus;
		root.classList.add("starve-leaderboard");
		root.hidden = true;
		root.setAttribute("role", "dialog");
		root.setAttribute("aria-labelledby", uid + "-title");
		root.tabIndex = -1;
		root.innerHTML = '<div class="sl-body">' +
			'<header class="sl-header"><span class="sl-emblem" aria-hidden="true"><img src="' + asset("leaderboard-icon.png") + '" alt=""></span>' +
			'<div class="sl-title"><h2 id="' + uid + '-title">LEADERBOARD</h2><p data-field="caption"></p></div>' +
			'<button type="button" class="sl-close" data-action="close" aria-label="Close the leaderboard" title="Close">' + sprite("close-button-account") + '</button></header>' +
			'<div class="sl-pickers"><div class="sl-picker" data-field="picker">' +
			'<button type="button" class="sl-mode" data-action="modes" aria-haspopup="listbox" aria-expanded="false" aria-controls="' + uid + '-modes">' +
			'<span class="sl-art" data-field="mode-art"></span><span class="sl-picked"><small>GAME MODE</small><b data-field="mode-name"></b></span><span class="sl-chevron" aria-hidden="true"></span></button>' +
			'<div class="sl-options" role="listbox" id="' + uid + '-modes" aria-label="Game mode" data-field="modes" hidden>' + modes.map(option).join("") + '</div></div>' +
			'<label class="sl-season"><small>SEASON</small><select data-field="season"></select><span class="sl-chevron" aria-hidden="true"></span></label></div>' +
			'<div class="sl-filters"><div class="sl-filter" role="group" aria-label="Period"><span class="sl-label" aria-hidden="true">PERIOD</span>' + pills("range", ranges) + '</div>' +
			'<div class="sl-filter" role="group" aria-label="Rank by"><span class="sl-label" aria-hidden="true">RANK BY</span>' + pills("sort", sorts) + '</div></div>' +
			'<div class="sl-board" data-field="board" role="region" aria-label="Rankings" tabindex="0"><div class="sl-table" role="table" aria-label="Rankings">' +
			'<div class="sl-thead" role="rowgroup"><div class="sl-row sl-head" role="row"><span class="sl-cell sl-col-rank" role="columnheader">#</span><span class="sl-cell sl-col-name" role="columnheader">PLAYER</span><span class="sl-cell sl-col-level" role="columnheader" title="Season level">LVL</span>' +
			head("kill", "KILLS") + head("time", "DAYS") + head("score", "SCORE") + '</div></div>' +
			'<div class="sl-rows" role="rowgroup" data-field="rows"></div></div>' +
			'<div class="sl-state" data-field="state" hidden><b data-field="state-title"></b><span data-field="state-text"></span><button type="button" class="sl-pill" data-action="retry">TRY AGAIN</button></div></div>' +
			'<footer class="sl-footer"><label class="sl-search"><svg viewBox="0 0 16 16" aria-hidden="true"><circle cx="6.5" cy="6.5" r="4.5"></circle><path d="M10 10l4 4"></path></svg>' +
			'<input type="search" data-field="search" placeholder="Find a player" aria-label="Find a player" maxlength="16" autocomplete="off" spellcheck="false"></label>' +
			'<span class="sl-count" data-field="count" role="status"></span><button type="button" class="sl-pill sl-me" data-action="me" hidden></button></footer></div>';
		function field(name) { return root.querySelector('[data-field="' + name + '"]'); }
		function set(name, value) { field(name).textContent = value; }
		function key(board) { return [board.season, board.mode, board.range, board.sort].join("/"); }
		// Only the current season has weekly and daily boards, and they rank one mode at a time
		function lockOf(board) {
			return board.mode === "total" ? "Pick a mode for its weekly and daily boards" : board.season < seasonCount - 1 ? "Past seasons keep their whole-season board" : "";
		}
		function selected() {
			var board = { mode: choice.mode, range: choice.range, sort: choice.sort, season: Math.min(choice.season, seasonCount - 1) };
			if (lockOf(board)) board.range = "all";
			return board;
		}
		function player() {
			try { return options.player ? String(options.player() || "") : ""; } catch (error) { return ""; }
		}
		function fillSeasons() {
			var select = field("season");
			select.textContent = "";
			for (var i = seasonCount - 1; i >= 0; i--) {
				var option = document.createElement("option");
				option.value = i;
				option.textContent = "Season " + (i + 1) + (i === seasonCount - 1 ? " · Current" : "");
				select.appendChild(option);
			}
		}
		function element(tag, className, text) {
			var node = document.createElement(tag);
			if (className) node.className = className;
			if (text !== undefined) node.textContent = text;
			return node;
		}
		function cell(column, text) {
			var node = element("span", "sl-cell sl-col-" + column, text);
			node.setAttribute("role", "cell");
			return node;
		}
		// Phones only show the stat of the ranking: the others go under the name
		function meta(row, sort) {
			var parts = row.level ? ["LVL " + row.level] : [];
			if (sort !== "kill") parts.push(plural(format(row.kills), "kill"));
			if (sort !== "time") parts.push(plural(days(row.time), "day"));
			if (sort !== "score") parts.push(format(row.score) + " pts");
			return parts.join(" · ");
		}
		// A line of the window on the board, filled again as the board scrolls
		function rowElement() {
			var line = element("div", "sl-row"), name = cell("name"), who = element("span", "sl-name");
			line.setAttribute("role", "row");
			who.append(element("b"), element("i", "sl-you", "YOU"));
			name.append(who, element("small", "sl-meta"));
			line.append(cell("rank"), name, cell("level"), cell("kill"), cell("time"), cell("score"));
			line.firstChild.appendChild(element("b", "sl-rank"));
			return line;
		}
		function fill(line, row, index, step) {
			// Свой — по id аккаунта, не по нику: у двух аккаунтов ник может быть один (владелец, 2026-11-29: «YOU» стояло
			// у чужой строки с тем же ником)
			var mine = !!shown.me && row.id === shown.me, flash = mine && Date.now() < flashUntil;
			line.style.transform = "translateY(" + index * step + "px)";
			if (line.row === row && line.mine === mine && line.flash === flash) return;
			var cells = line.children, who = cells[1].firstChild;
			line.row = row;
			line.mine = mine;
			line.flash = flash;
			line.className = "sl-row" + (row.rank <= 3 ? " is-top is-top" + row.rank : "") + (mine ? " is-me" : "") + (flash ? " is-flash" : "");
			line.setAttribute("aria-rowindex", String(index + 2));
			cells[0].firstChild.textContent = row.rank;
			who.firstChild.textContent = row.name;
			who.title = row.name;
			who.lastChild.hidden = !mine;
			cells[1].lastChild.textContent = meta(row, shown.sort);
			cells[2].textContent = row.level ? String(row.level) : "—";
			cells[3].textContent = format(row.kills);
			cells[4].textContent = days(row.time);
			cells[5].textContent = format(row.score);
		}
		// Only the lines in view are in the page: a board of 1000 players costs the same as one of 30
		var pool = [], flashUntil = 0, drawing = false;
		function step() { return parseFloat(getComputedStyle(field("rows")).getPropertyValue("--sl-pitch")) || 31; }
		function draw() {
			drawing = false;
			if (shown.kind !== "rows") return;
			var list = shown.list, rows = field("rows"), board = field("board"), pitch = step();
			var top = board.scrollTop - rows.offsetTop;
			var first = Math.max(0, Math.floor(top / pitch) - 6), last = Math.min(list.length, Math.ceil((top + board.clientHeight) / pitch) + 6);
			rows.style.height = list.length * pitch + "px";
			while (pool.length < last - first) pool.push(rows.appendChild(rowElement()));
			pool.forEach(function (line, i) {
				line.hidden = first + i >= last;
				if (!line.hidden) fill(line, list[first + i], first + i, pitch);
			});
		}
		function redraw() {
			if (drawing) return;
			drawing = true;
			requestAnimationFrame(draw);
		}
		function clearRows() {
			pool = [];
			field("rows").textContent = "";
			field("rows").style.height = "";
		}
		function state(title, text, retry) {
			var box = field("state");
			box.hidden = !title;
			set("state-title", title || "");
			set("state-text", text || "");
			box.querySelector('[data-action="retry"]').hidden = !retry;
		}
		function emptyText(board) {
			if (board.season < seasonCount - 1) return "Nobody was ranked in season " + (board.season + 1) + ".";
			return board.range === "today" ? "Finish a run today to take the first place." : board.range === "week" ? "Finish a run this week to take the first place." : "Play this season to take the first place.";
		}
		function showLoading() {
			if (shown.kind === "loading") return;
			shown = { kind: "loading", rows: [], list: [] };
			clearRows();
			var rows = field("rows");
			rows.setAttribute("aria-hidden", "true");
			for (var i = 0; i < 9; i++) {
				var line = element("div", "sl-row sl-bones");
				["rank", "name", "level", "kill", "time", "score"].forEach(function (column) { line.appendChild(element("span", "sl-cell sl-col-" + column)).appendChild(element("i")); });
				rows.appendChild(line);
			}
			state();
		}
		function showError() {
			if (shown.kind === "error") return;
			shown = { kind: "error", rows: [], list: [] };
			clearRows();
			state("The leaderboard did not answer", "Check your connection, then try again.", true);
		}
		function showRows(id, entry, board) {
			var me = player();
			if (shown.kind === "rows" && shown.entry === entry && shown.me === me) return;
			if (shown.kind !== "rows") clearRows();
			if (shown.id !== id) field("board").scrollTop = 0;
			field("rows").removeAttribute("aria-hidden");
			shown = { kind: "rows", id: id, entry: entry, me: me, sort: board.sort, rows: entry.rows, list: entry.rows, empty: emptyText(board) };
			pool.forEach(function (line) { line.row = undefined; });
		}
		function indexOfMe(list) {
			for (var i = 0; shown.me && i < list.length; i++) if (list[i].id === shown.me) return i;
			return -1;
		}
		// The search only keeps some lines: each player keeps the rank of the board
		function filter() {
			var words = field("search").value.trim().toLowerCase(), rows = shown.rows;
			shown.list = !words ? rows : rows.filter(function (row) { return row.key.indexOf(words) !== -1; });
			if (shown.kind === "rows") {
				if (!rows.length) state("Nobody is ranked here yet", shown.empty);
				else if (!shown.list.length) state("No player found", "Nobody named “" + field("search").value.trim() + "” on this board.");
				else state();
			}
			root.querySelector(".sl-table").setAttribute("aria-rowcount", String(shown.list.length + 1));
			var mine = rows[indexOfMe(rows)], me = root.querySelector('[data-action="me"]');
			me.hidden = !mine;
			if (mine) { me.textContent = "YOU · #" + mine.rank; me.setAttribute("aria-label", "Show your rank: number " + mine.rank); }
			count(words, shown.list.length);
			draw();
		}
		function count(words, visible) {
			var id = key(selected()), total = shown.rows.length, text = "";
			if (shown.kind === "loading") text = "Loading…";
			else if (shown.kind === "rows" && total) text = words ? visible + " of " + total : total >= TOP ? "Top " + TOP : plural(String(total), "player");
			if (shown.kind === "rows" && loading[id]) text += (text ? " · " : "") + "Updating…";
			set("count", text);
		}
		function jumpToMe() {
			if (indexOfMe(shown.list) === -1) { field("search").value = ""; filter(); }
			var index = indexOfMe(shown.list);
			if (index === -1) return;
			var board = field("board"), pitch = step();
			board.scrollTop = Math.max(0, field("rows").offsetTop + index * pitch - (board.clientHeight - pitch) / 2);
			flashUntil = Date.now() + 1400;
			draw();
			// The flash is over: the line loses it, so that the next jump flashes again
			global.setTimeout(redraw, 1500);
		}
		// Ask the board, unless it was asked a moment ago: the answer of a board no
		// longer chosen is kept for later, only the chosen board is shown
		function ask(board, id) {
			var answered = false;
			function done(lines) {
				if (answered) return;
				answered = true;
				delete loading[id];
				if (Array.isArray(lines)) boards[id] = { rows: parse(lines, options.level), time: Date.now() };
				else failed[id] = true;
				if (key(selected()) === id) update();
			}
			try { options.load({ mode: board.mode, range: board.range, sort: board.sort, season: board.season }, done); } catch (error) { done(null); }
		}
		function update() {
			var board = selected(), id = key(board), lock = lockOf(board), total = board.mode === "total";
			root.dataset.sort = board.sort;
			root.querySelectorAll("[data-mode]").forEach(function (option) { option.setAttribute("aria-selected", String(option.dataset.mode === board.mode)); });
			if (field("mode-art").dataset.shown !== board.mode) {
				field("mode-art").dataset.shown = board.mode;
				field("mode-art").innerHTML = icon(board.mode);
				set("mode-name", label(modes, board.mode)[1]);
			}
			root.querySelectorAll("[data-range]").forEach(function (pill) {
				var off = !!lock && pill.dataset.range !== "all";
				pill.setAttribute("aria-pressed", String(pill.dataset.range === board.range));
				pill.setAttribute("aria-disabled", String(off));
				if (off) pill.title = lock; else pill.removeAttribute("title");
			});
			root.querySelectorAll("[data-sort]").forEach(function (item) {
				var on = item.dataset.sort === board.sort;
				if (item.tagName === "BUTTON") { item.setAttribute("aria-pressed", String(on)); return; }
				if (on) item.setAttribute("aria-sort", "descending"); else item.removeAttribute("aria-sort");
				item.title = columns[item.dataset.sort][total ? 0 : 1];
			});
			field("season").value = String(board.season);
			set("caption", "Season " + (board.season + 1) + " · " + label(modes, board.mode)[2] + " · " + (total ? "Season totals" : "Best runs of " + label(ranges, board.range)[2]));
			var entry = boards[id], fresh = entry && Date.now() - entry.time <= maxAge;
			var asking = !root.hidden && !fresh && !loading[id] && !failed[id] && !!options.load;
			if (asking) loading[id] = true;
			if (entry) showRows(id, entry, board);
			else if (failed[id] || !options.load) showError();
			else showLoading();
			filter();
			if (asking) ask(board, id);
		}
		function choose(change) {
			Object.keys(change).forEach(function (name) { choice[name] = change[name]; });
			update();
		}
		// The list of the modes: opened on the chosen one, closed by a choice, Escape or a click elsewhere
		var picker = field("picker"), list = field("modes"), opener = picker.querySelector('[data-action="modes"]');
		function openModes() {
			if (!list.hidden) return;
			list.hidden = false;
			opener.setAttribute("aria-expanded", "true");
			(list.querySelector('[aria-selected="true"]') || list.firstElementChild).focus({ preventScroll: true });
			document.addEventListener("pointerdown", outside, true);
		}
		function closeModes(refocus) {
			if (list.hidden) return;
			list.hidden = true;
			opener.setAttribute("aria-expanded", "false");
			document.removeEventListener("pointerdown", outside, true);
			if (refocus) opener.focus({ preventScroll: true });
		}
		function outside(event) { if (!picker.contains(event.target)) closeModes(false); }
		opener.addEventListener("keydown", function (event) {
			if (event.key === "ArrowDown" || event.key === "ArrowUp") { event.preventDefault(); openModes(); }
		});
		list.addEventListener("keydown", function (event) {
			var items = Array.prototype.slice.call(list.children), index = items.indexOf(document.activeElement);
			var next = { ArrowDown: index + 1, ArrowUp: index - 1, Home: 0, End: items.length - 1 }[event.key];
			if (next !== undefined) { event.preventDefault(); items[Math.max(0, Math.min(items.length - 1, next))].focus(); }
			else if (event.key === "Escape") { event.preventDefault(); event.stopPropagation(); closeModes(true); }
			else if (event.key === "Tab") closeModes(false);
		});
		root.addEventListener("click", function (event) {
			var target = event.target.closest("[data-mode],[data-range],[data-sort],[data-action]");
			if (!target) return;
			if (target.dataset.mode) { closeModes(true); choose({ mode: target.dataset.mode }); }
			else if (target.dataset.range) { if (target.getAttribute("aria-disabled") !== "true") choose({ range: target.dataset.range }); }
			else if (target.dataset.sort) choose({ sort: target.dataset.sort });
			else if (target.dataset.action === "modes") { if (list.hidden) openModes(); else closeModes(true); }
			else if (target.dataset.action === "close") { if (options.onClose) options.onClose(); }
			else if (target.dataset.action === "retry") { delete failed[key(selected())]; update(); }
			else if (target.dataset.action === "me") jumpToMe();
		});
		field("season").addEventListener("change", function (event) { choose({ season: Number(event.target.value) }); });
		field("search").addEventListener("input", filter);
		field("board").addEventListener("scroll", redraw, { passive: true });
		if (global.ResizeObserver) new global.ResizeObserver(redraw).observe(field("board"));
		// Escape empties the search first, then closes the leaderboard
		field("search").addEventListener("keydown", function (event) {
			if (event.key === "Escape" && event.target.value) { event.preventDefault(); event.stopPropagation(); event.target.value = ""; filter(); }
		});
		root.addEventListener("keydown", function (event) {
			if (event.key === "Escape" && options.onClose) { event.preventDefault(); event.stopPropagation(); options.onClose(); }
		});
		// The menu under the leaderboard doesn't see its clicks
		["mousedown", "mouseup", "mousemove", "touchstart", "touchend"].forEach(function (type) {
			root.addEventListener(type, function (event) { event.stopPropagation(); }, { passive: true });
		});
		fillSeasons();
		return {
			show: function () {
				failed = {};
				if (root.hidden) { previousFocus = document.activeElement; root.hidden = false; root.focus({ preventScroll: true }); }
				update();
			},
			hide: function () {
				if (root.hidden) return;
				var focused = root.contains(document.activeElement);
				closeModes(false);
				root.hidden = true;
				if (focused && previousFocus && previousFocus.isConnected) previousFocus.focus({ preventScroll: true });
			},
			// The number of seasons, the last one is the current one (an account knows it)
			seasons: function (count) {
				count = Math.max(1, Math.floor(number(count)) || 1);
				if (count !== seasonCount) {
					if (choice.season >= seasonCount - 1) choice.season = count - 1;
					seasonCount = count;
					choice.season = Math.min(choice.season, count - 1);
					fillSeasons();
				}
				if (!root.hidden) update();
			}
		};
	}
	global.StarveLeaderboard = { create: create, parse: parse, decodeName: decodeName };
})(window);
