"use strict";
// Архив лидербордов оригинала за прошлые сезоны (владелец, 2026-11-27): сезоны 1–8 (season 0…7) — как у оригинала, целиком;
// наш текущий сезон (config.CURRENT_SEASON = 8, «сезон 9») — свой (results.js). Качает
//   https://token.starve.io/leaderboard?range=all&mode=<total|normal|forest|zombie|vampire>&sort=<score|kill|time>&season=0…7
// (прошлые сезоны у клиента — только range=all) в api/original_boards/<season>-<mode>-<sort>.json — строки как у оригинала:
// [дата, имя base64, режим, очки, дни, убийства, очки сезона, id-хеш], до 1000. Каждая строка проверяется (типы, длины) и
// пишется заново — лишнего не пропускаем. Один раз; запустить снова — перекачает:
//   node api/tools/fetch_original_boards.js       — сезоны 0…7, все 5 досок
//   node api/tools/fetch_original_boards.js 8     — сезон 8 (наш «сезон 9», у оригинала идёт сейчас): только доски режимов,
//     без total — рекорды оригинала на досках режимов нашего сезона вместе с нашими (results.js; владелец, 2026-11-27).
//     Снимок на момент запуска; запустить снова — обновит
const fs = require("fs");
const path = require("path");

const OUT = path.join(__dirname, "..", "original_boards");
const ONE_SEASON = process.argv[2] === undefined ? null : Number(process.argv[2]);
if (ONE_SEASON !== null && !(Number.isInteger(ONE_SEASON) && ONE_SEASON >= 0 && ONE_SEASON < 100)) throw new Error("сезон — целое число");
const SEASON_LIST = ONE_SEASON === null ? [0, 1, 2, 3, 4, 5, 6, 7] : [ONE_SEASON];
const MODES = ONE_SEASON === null ? ["total", "normal", "forest", "zombie", "vampire"] : ["normal", "forest", "zombie", "vampire"];
const SORTS = ["score", "kill", "time"];
const UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/131.0 Safari/537.36";
const num = v => typeof v === "number" && Number.isFinite(v) ? v : 0;
const str = (v, max) => typeof v === "string" && v.length <= max ? v : "";

function clean(data) {
	if (!Array.isArray(data)) throw new Error("не массив");
	return data.filter(r => Array.isArray(r) && r.length >= 7).slice(0, 1000)
		.map(r => [num(r[0]), str(r[1], 200), num(r[2]), num(r[3]), num(r[4]), num(r[5]), num(r[6]), str(r[7], 128)]);
}

(async () => {
	fs.mkdirSync(OUT, { recursive: true });
	let rows = 0, files = 0;
	for (const season of SEASON_LIST)
		for (const mode of MODES)
			for (const sort of SORTS) {
				const url = "https://token.starve.io/leaderboard?range=all&mode=" + mode + "&sort=" + sort + "&season=" + season;
				let board = null;
				for (let attempt = 1; attempt <= 3 && !board; attempt++) {
					try {
						const r = await fetch(url, { headers: { "User-Agent": UA, Accept: "application/json" }, signal: AbortSignal.timeout(20000) });
						if (r.status !== 200) throw new Error("HTTP " + r.status);
						const text = await r.text();
						board = text.trim() === "0" ? [] : clean(JSON.parse(text));
					} catch (e) {
						console.log("  повтор", season, mode, sort, "—", e.message);
						await new Promise(res => setTimeout(res, 2000 * attempt));
					}
				}
				if (!board) throw new Error("не скачалось: " + url);
				fs.writeFileSync(path.join(OUT, season + "-" + mode + "-" + sort + ".json"), JSON.stringify(board));
				rows += board.length; files++;
				console.log(season, mode, sort, board.length);
				await new Promise(res => setTimeout(res, 400));   // не частим
			}
	console.log("готово:", files, "досок,", rows, "строк →", OUT);
})().catch(e => { console.error(e.message); process.exit(1); });
