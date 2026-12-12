"use strict";
// Горячий бэкап базы аккаунтов (Roadmap, этап 3, п. 12; владелец, 2026-11-27). API не останавливается: VACUUM INTO снимает
// целостный снимок из своей транзакции чтения (WAL — пишущим она не мешает), снимок проверяется (integrity_check) и сжимается.
//
//   node tools/backup.js /var/backups/starve2        — служба starve2-backup (deploy/systemd, таймер раз в час, Франкфурт)
//
// В каталоге:
//   hourly/accounts-YYYYMMDD-HHMMSS.db.gz   — каждый запуск, последние BACKUP_HOURLY_KEEP (48)
//   daily/accounts-YYYYMMDD.db.gz           — первая копия суток (UTC), последние BACKUP_DAILY_KEEP (30)
//   latest.db.gz                            — последняя: её забирает Атланта (deploy/backup/pull_backup.sh)
// База — DB_FILE или ../data/accounts.db (как в config.js; config не грузим — секреты бэкапу не нужны).
// Не вышло (база битая, места нет) — код выхода 1 и ошибка в журнале (journalctl -u starve2-backup), старые копии не трогаются.
// Восстановление — deploy/README.md, «Бэкапы базы».
const fs = require("fs");
const path = require("path");
const zlib = require("zlib");
const { pipeline } = require("stream/promises");
const { DatabaseSync } = require("node:sqlite");

const DB_FILE = process.env.DB_FILE || path.join(__dirname, "..", "data", "accounts.db");
const DIR = path.resolve(process.argv[2] || process.env.BACKUP_DIR || "");
const HOURLY_KEEP = Math.max(1, Number(process.env.BACKUP_HOURLY_KEEP) || 48);
const DAILY_KEEP = Math.max(1, Number(process.env.BACKUP_DAILY_KEEP) || 30);

const pad = n => String(n).padStart(2, "0");
function stamp(d) {
	return `${d.getUTCFullYear()}${pad(d.getUTCMonth() + 1)}${pad(d.getUTCDate())}-${pad(d.getUTCHours())}${pad(d.getUTCMinutes())}${pad(d.getUTCSeconds())}`;
}

// Последние keep файлов accounts-*.db.gz в каталоге (имена сортируются по времени), остальные — прочь
function rotate(dir, keep) {
	const files = fs.readdirSync(dir).filter(f => /^accounts-\d{8}(-\d{6})?\.db\.gz$/.test(f)).sort();
	for (const f of files.slice(0, Math.max(0, files.length - keep))) fs.unlinkSync(path.join(dir, f));
	return Math.max(0, files.length - keep);
}

async function gzip_to(src, dst) {
	const tmp = dst + ".tmp";
	await pipeline(fs.createReadStream(src), zlib.createGzip({ level: 6 }), fs.createWriteStream(tmp, { mode: 0o600 }));
	fs.renameSync(tmp, dst);   // целиком или никак: Атланта не заберёт недописанный
}

async function main() {
	if (!process.argv[2] && !process.env.BACKUP_DIR) throw new Error("каталог бэкапов не задан: node tools/backup.js <каталог>");
	if (!fs.existsSync(DB_FILE)) throw new Error("нет базы " + DB_FILE);
	const hourly = path.join(DIR, "hourly"), daily = path.join(DIR, "daily");
	for (const d of [DIR, hourly, daily]) fs.mkdirSync(d, { recursive: true, mode: 0o700 });

	const now = new Date();
	const snap = path.join(DIR, `.snapshot-${process.pid}.db`);
	fs.rmSync(snap, { force: true });   // VACUUM INTO не пишет поверх непустого файла
	try {
		// 1. Снимок. Только чтение: бэкап базу не меняет ни при каком раскладе
		const src = new DatabaseSync(DB_FILE, { readOnly: true });
		try {
			src.exec("PRAGMA busy_timeout = 10000;");
			src.exec("VACUUM INTO '" + snap.replace(/'/g, "''") + "'");
		} finally { src.close(); }

		// 2. Проверка снимка: целостность и что это наша база
		const chk = new DatabaseSync(snap, { readOnly: true });
		let accounts;
		try {
			const ic = chk.prepare("PRAGMA integrity_check").all().map(r => Object.values(r)[0]);
			if (ic.length !== 1 || ic[0] !== "ok") throw new Error("снимок битый: " + ic.slice(0, 5).join("; "));
			accounts = chk.prepare("SELECT COUNT(*) AS n FROM accounts").get().n;
		} finally { chk.close(); }

		// 3. Сжать: часовая, суточная (первая за сутки UTC), последняя
		const name = `accounts-${stamp(now)}.db.gz`;
		const out = path.join(hourly, name);
		await gzip_to(snap, out);
		const day = path.join(daily, `accounts-${stamp(now).slice(0, 8)}.db.gz`);
		if (!fs.existsSync(day)) fs.copyFileSync(out, day);
		fs.copyFileSync(out, path.join(DIR, "latest.db.gz.tmp"));
		fs.renameSync(path.join(DIR, "latest.db.gz.tmp"), path.join(DIR, "latest.db.gz"));

		// 4. Старые — прочь
		const gone = rotate(hourly, HOURLY_KEEP) + rotate(daily, DAILY_KEEP);

		const kb = f => Math.round(fs.statSync(f).size / 1024);
		console.log(`backup ok: ${accounts} accounts, db ${kb(snap)} KB, gz ${kb(out)} KB → hourly/${name}` +
			(gone ? `, removed ${gone} old` : ""));
	} finally {
		fs.rmSync(snap, { force: true });
	}
}

main().catch(err => {
	console.error("backup FAILED:", err && err.message || err);
	process.exitCode = 1;
});
