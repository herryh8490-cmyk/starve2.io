const fs = require('fs');
const path = require('path');

// Укажи здесь точные пути к твоим файлам внутри папки frontend.
// Библиотеки (jquery, howler) сюда не пишем, они подключаются отдельно.
const files = [
    // утилиты
    'enviroment/enviroments.js',        // выбор среды где выполняется клиент
    'utils/random.js',                  // случайные числа  
    'anticheat/entrypoint_encode.js',// шифрация эндпоинта
    'utils/utils.js',                   // утилиты
    'utils/cookie.js',                  // куки для токенов
    'utils/devices.js',                 // константы для клавиатуры и мыши до 4 почемуто а не 9 ну ладно
    'utils/canvas.js',                  // создание конваса и переменных для него geolocate.js
    'utils/geolocate.js',               // определение языка по временной зоне
    // карта
    'utils/rng.js',                     // рандомная генерация карты по сиду
    'world/map.js',                     // конфиг карты на normal mode    
    'world/const.js',                   // Константы, спрайты и переводы
    // Тексты     
    'text/ids.js',                      // все тексты в игре | ids = info dead scene?
    'text/english.js',                  // перевод | словарь
    'text/russian.js',                  // перевод | словарь
    'text/portuguese.js',               // перевод | словарь
    'text/spanish.js',                  // перевод | словарь
    'text/german.js',                   // перевод | словарь
    'text/polish.js',                   // перевод | словарь
    'text/french.js',                   // перевод | словарь
    'text/translate.js',                // функционал для переводов             --- с этого начинают различатся мобилка и десктоп
    // картинки и анимации
    'graphics/images.js',               // картинки и ... кнопки? кнопок таких нет в сборках других
    'graphics/flat.js',                 // спрайты, миникарта, и ещё много чего (30 000 строк кода)
    'graphics/loader.js',               // инвентарь и все кнопки предметов inv
    'graphics/draw.js',                 // текст на предметах и сами предметы уже на карте (спайки, экстракторы, боксы, ячейка сундука), животные, карта, ресурсы
    'graphics/gui.js',                  // позиция мыши, анимации при наведении на кнопку, появляющееся описание при наведении на кнопку режима
    // сеть
    'network/client.js',                // сетевая клиентская часть пакеты, вебсокет
    // игровые обьекты
    'world/world.js',                   // константы мира и обьекты карты (кусты, биомы, вода и тд)
    'world/user.js',                    // информация об обьектах мельницы, печки, тотемы. информация о хп у построек, камера и мышь, полоски температуры и тд
    // 'anticheat/iframe_check.js',
    // 'anticheat/native_check.js',     // проверка менялась ли функция
    'views/loader.js',                  // загрузка картинок, списка серверов, ночных дневных скинов, как загрузится плашка loading смещается
    'views/leaderboard.js',             // лидерборд меню — окно оригинала (StarveLeaderboard), стили css/leaderboard_style.css
    'views/profile.js',                 // профиль меню — окно оригинала (StarveProfile), стили css/profile_style.css
    'views/login.js',                   // окно входа по почте и паролю (StarveLogin, наше), стили — там же, css/profile_style.css
    'views/hud.js',                     // HUD как у оригинала: элементы экрана двигаются, растут, прозрачнеют; редактор #hud_editor
    'views/ui.js',                     // отображение рюкзаков, скинов, лидерборда и опять кнопок только на этот раз уже LOGIN и тд | для мобилки часть перенесена на div с canvas
    'views/game.js',                    // показывает куда будет поставлена постройка preview, показывает сверху надпись если кто-то вышел, людей на карет и тд | Dpad добавлен которого нет на десктопе
    'views/scoreboard.js',              // показывает количество очков в сцене после смерти
    // howler у всех зачем?
    'audio/sample.js',                  // звук
    'audio/area.js',                    // звук
    'audio/player.js',                  // звук
    'audio/audio.js',                   // звук
    'main.js',                          // main.js всегда последний. Версионирование и
    // 'utils/ads.js',                  // реклама
    'utils/account.js'                  // вход в аккаунт, взаимодействия с аккаунтом и покупки и глобальный лидерборд
    
    // не добавлены
    // world/map2.js world/mapz.js (zombie mode) ушли в прошлое из-за системы генерации по сидам.       -- оставлены если ещё буду возвращаться к без сидовой версии
    // graphics/tub.js только на мобильной версии                                                       -- удалён
    // utils/sha1.min.js для минификации                                                                -- оставлю
    // utils/iframe.js я хз для чего надо                                                               -- проверка на iframe окно перенёс в античит
    // utils/hammer.js для управления на телефоне                                                       -- удалён
    // anticheat/native_check.js ещё не добавил но позже добавлю как и anticheat/entrypoint_encode.js   -- использую
    // второй перевод в world/translation.js                                                            -- удалён
    // utils/iap.js для покупок и рекламы на телефоне                                                   -- удалён
    
];

const outputFile = path.join(__dirname, '../static/js/client.js');
let bundle = '/* Starve.io Custom Compiled Client */\n\n';

files.forEach(file => {
    try {
        const filePath = path.join(__dirname, file);
        if (fs.existsSync(filePath)) {
            bundle += `\n/* --- SOURCE: ${file} --- */\n\n`;
            bundle += fs.readFileSync(filePath, 'utf8') + '\n';
            console.log(`[+] Успешно вклеен: ${file}`);
        } else {
            console.log(`[-] ПРОПУЩЕН (файл не найден): ${file}`);
        }
    } catch (err) {
        console.error(`[!] Ошибка чтения файла ${file}:`, err);
    }
});

fs.writeFileSync(outputFile, bundle);
console.log(`\n[V] Готово! Итоговый файл сохранен как: ${outputFile}`);

// Минифицированный клиент (Roadmap, этап 2, п. 6; владелец, 2026-11-27): исходники в frontend/ и static/js/client.js — читаемые,
// страница грузит static/js/client.min.js (index.html), на сайт идёт он. terser (frontend/package.json, `npm ci` в frontend):
//   mangle без toplevel — глобальные имена (их зовут из index.html и друг из друга через window["…"]) не трогаются, только
//   локальные; свойства не переименовываются (пакеты, JSON, LANG); compress без unsafe; console.log и console.debug убираются.
// Карта исходников — frontend/dist/client.min.js.map (по строкам client.js; на сайт не заливать, в client.min.js ссылки на неё нет)
async function minify() {
    let terser;
    try { terser = require('terser'); } catch (e) {
        console.log('[!] terser не установлен (cd frontend && npm ci) — client.min.js НЕ обновлён');
        process.exitCode = 1;
        return;
    }
    const result = await terser.minify({ 'client.js': bundle }, {
        ecma: 2020,
        compress: { passes: 2, pure_funcs: ['console.log', 'console.debug'] },
        mangle: { toplevel: false },
        format: { comments: false },
        sourceMap: { filename: 'client.min.js' },
    });
    const minFile = path.join(__dirname, '../static/js/client.min.js');
    const distDir = path.join(__dirname, 'dist');
    fs.writeFileSync(minFile, result.code);
    fs.mkdirSync(distDir, { recursive: true });
    fs.writeFileSync(path.join(distDir, 'client.min.js.map'), result.map);
    const kb = n => Math.round(n / 1024) + ' КБ';
    console.log(`[V] Минифицирован: ${minFile} — ${kb(Buffer.byteLength(result.code))} (был ${kb(Buffer.byteLength(bundle))})`);
}

minify().catch(err => { console.error('[!] Минификация не удалась:', err.message || err); process.exitCode = 1; });