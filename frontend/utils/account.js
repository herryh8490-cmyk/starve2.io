// Наш API (api/) — https://api.<домен сайта>/ (сервер Франкфурт, deploy/nginx/frankfurt.conf); сайт — https://<домен>/
// (FlokiNET). Открыт с localhost — API на этой же машине (node server.js в api/)
var DB = "https://api." + location.hostname.replace(/^www\./, "") + "/";
if (location.hostname === "localhost" || location.hostname === "127.0.0.1") {
  DB = "http://localhost:3002/";
}

// API — другой origin, чем сайт: свои куки браузер туда сам не несёт. До релиза Cloudflare пускает на api.<домен> только
// с кукой s2pass (правило WAF, deploy/README.md) — поэтому каждый XHR к API — с withCredentials (API отвечает
// Access-Control-Allow-Credentials только сайту, api/server.js). Ключ входа — по-прежнему в теле запроса, не в куках
(function () {
  var open = XMLHttpRequest.prototype.open;
  XMLHttpRequest.prototype.open = function (method, url) {
    var result = open.apply(this, arguments);
    if (typeof url === "string" && url.indexOf(DB) === 0) this.withCredentials = true;
    return result;
  };
})();

// Вход — наш API (api/, владелец, 2026-11-25): Google (Google Identity Services, токен-клиент) со своим id приложения
// (gapi.auth2 с id оригинала на нашем домене не работает, а новым приложениям Google его не даёт). Facebook убран (владелец,
// 2026-11-27): ни входа, ни импорта. Ответ — профиль, как у login оригинала, + id аккаунта и ключ входа (key). Ключ лежит в
// localStorage (SESSION_STORAGE) 30 дней — повторный вход без Google (restore) — и уходит в handshake игры вместо хвоста токена Google:
// userId — id аккаунта, userToken — ключ.
// OAuth-клиент Web «Web client 1» (Google Auth Platform, владелец, 2026-11-25; origins — localhost:8080, localhost; домен
// добавить туда же). Тот же id — GOOGLE_CLIENT_ID в api/config.js. Id не секретный, секрет клиента нам не нужен
var GOOGLE_CLIENT_ID = "";
var SESSION_STORAGE = "starve_session";
var SESSION_DAYS = 30;

var __GOOGLE_LOGIN__ = 0;          // 1 был Facebook — убран
var __PASSWORD_LOGIN__ = 2;   // по почте и паролю или ключом starve_account (наше, у оригинала нет)

var userLoginType = undefined;
var userToken = undefined;   // ключ входа нашего API
var userId = undefined;      // id аккаунта в нашем API
var userData = undefined;    // профиль из последнего ответа API

var userAlreadyLoggedIn = 0;

window.onUserLogin = function () {
  userAlreadyLoggedIn = 1;
};

// POST в наш API (JSON); done (ответ) — всегда объект, при сбое сети — { error: "network" }
function api_post(path, body, done, timeout_ms) {
  var xhr = new XMLHttpRequest();
  xhr.open("POST", DB + path);
  xhr.setRequestHeader("Content-Type", "application/json");
  if (timeout_ms) xhr.timeout = timeout_ms;   // вышло время — readyState 4 со статусом 0 → { error: "network" }
  xhr.onreadystatechange = function () {
    if (this.readyState !== 4) return;
    var data = null;
    if (this.status === 200 || this.status === 429)
      try { data = JSON.parse(xhr.responseText); } catch (e) {}
    done(data && typeof data === "object" && !Array.isArray(data) ? data : { error: "network" });
  };
  xhr.send(JSON.stringify(body));
}

// Токен захода в игру (антибот; Roadmap, этап 2, п. 4; api/join.js): перед каждым подключением к игровому серверу, на 60 с,
// одноразовый. Игровой сервер проверяет его сам (server.cpp, join_token_ok). Не дали (API молчит 5 с, лимит, нет
// NODE_SECRET) — "": подключаемся без него, сервер с NODE_SECRET не пустит, без него (отладка, dev_ws) — пустит
// Аккаунт в игре (владелец, 2026-11-27): в токен API кладёт аккаунт, уровень, набор за хлеб и выбранную косметику, если она
// бесплатная или своя (api/shop.js, game_profile) — сервер берёт её оттуда, а не из handshake. Не вошёл — гость
function account_join_token() {
  var body = { skin: ui.skin, accessory: ui.accessory, bag: ui.bag, book: ui.book, crate: ui.crate, dead: ui.dead };
  if (userId !== undefined && userToken !== undefined) { body.userid = String(userId); body.key = userToken; }
  return new Promise(function (resolve) {
    api_post("join", body, function (data) { resolve(typeof data.t === "string" ? data.t : ""); }, 5000);
  });
}

function session_save() {
  try {
    localStorage.setItem(SESSION_STORAGE, JSON.stringify({ t: userLoginType, i: String(userId), k: userToken, d: Date.now() }));
  } catch (e) {}
}

function session_load() {
  try {
    var s = JSON.parse(localStorage.getItem(SESSION_STORAGE));
    if (s && typeof s.i === "string" && typeof s.k === "string" && s.k.length > 0 && Date.now() - s.d < SESSION_DAYS * 86400000)
      return s;
  } catch (e) {}
  session_clear();
  return undefined;
}

function session_clear() {
  try { localStorage.removeItem(SESSION_STORAGE); } catch (e) {}
}

// Вход прошёл (login или restore): запомнить аккаунт и ключ; дальше — как у оригинала (window.onUserLogin → профиль)
function account_logged(data, type, key) {
  if (key !== undefined) userToken = key;
  if (type !== undefined) userLoginType = type;
  delete data["key"];
  userData = data;
  userId = data["id"];
  session_save();
  window.onUserLogin(userId);
}

// type — __GOOGLE_LOGIN__, token — токен доступа Google (API проверяет его сам)
function account_login(type, token) {
  api_post("login", { type: type, token: token }, function (data) {
    if (data.error || typeof data["key"] !== "string") return;   // TODO: сообщение «не удалось войти»
    account_logged(data, type, data["key"]);
  });
}

// Способы входа — с API (GET /config; api/config.js, LOGIN_METHODS; владелец, 2026-11-26: вход можно переключить с Google
// на e-mail + пароль): login — из "google", "password"; mail — уходят ли коды на почту. Пока не пришло — как раньше: Google,
// канвас-окно входа. С "password" окно входа — HTML (views/login.js, ui.open_login)
var accountConfig = { login: ["google"], mail: 0 };
(function () {
  var xhr = new XMLHttpRequest();
  xhr.open("GET", DB + "config");
  xhr.onreadystatechange = function () {
    if (this.readyState !== 4 || this.status !== 200) return;
    try {
      var c = JSON.parse(xhr.responseText);
      if (c && Array.isArray(c["login"])) accountConfig = { login: c["login"], mail: c["mail"] ? 1 : 0 };
    } catch (e) {}
  };
  xhr.send();
})();

function account_method(name) {
  return accountConfig.login.indexOf(name) !== -1;
}

// Ответы API про вход, почту и пароль (api/server.js) — текстом для окна входа и профиля
var AUTH_ERRORS = {
  password: "Wrong e-mail or password.",
  email: "This is not an e-mail address.",
  weak: "The password needs 8 to 128 characters.",
  code: "The code is wrong or expired. Ask for a new one.",
  exists: "This e-mail already belongs to an account. Log in or reset the password.",
  mail: "E-mails cannot be sent right now. Try again later.",
  rate: "Too many attempts. Try again in a few minutes.",
  method: "This way to log in is turned off.",
  session: "Log in again.",
  done: "Your account already has an e-mail.",
  none: "This Starve.io account was never imported here. Log in another way.",
  format: "This is not the Starve.io account text. Copy it again.",
  facebook: "Only Starve.io accounts with Google login can be used here.",
  crowded: "Many players are doing this right now. Try again in a minute.",
  key: "Starve.io did not accept this text. Log in on starve.io again and copy a new one.",
  original: "Starve.io does not answer. Try again later.",
  proxy: "This is not available right now. Try again later.",
  data: "Starve.io sent unexpected data. Try again later.",
  network: "No connection to the server.",
};

// По-русски — окно входа и панель «Вход и пароль» (язык игры, GAME_LANG; владелец, 2026-11-27)
var AUTH_ERRORS_RU = {
  password: "Неверная почта или пароль.",
  email: "Это не адрес почты.",
  weak: "Пароль — от 8 до 128 символов.",
  code: "Код неверный или устарел. Запросите новый.",
  exists: "Эта почта уже привязана к аккаунту. Войдите или сбросьте пароль.",
  mail: "Письма сейчас не отправляются. Попробуйте позже.",
  rate: "Слишком много попыток. Попробуйте через несколько минут.",
  method: "Этот способ входа выключен.",
  session: "Войдите заново.",
  done: "У вашего аккаунта уже есть почта.",
  none: "Этот аккаунт Starve.io сюда не переносили. Войдите по-другому.",
  format: "Это не текст аккаунта Starve.io. Скопируйте его ещё раз.",
  facebook: "Здесь подходят только аккаунты Starve.io со входом через Google.",
  crowded: "Сейчас это делают многие игроки. Попробуйте через минуту.",
  key: "Starve.io не принял этот текст. Войдите на starve.io заново и скопируйте новый.",
  original: "Starve.io не отвечает. Попробуйте позже.",
  proxy: "Сейчас это недоступно. Попробуйте позже.",
  data: "Starve.io прислал непонятные данные. Попробуйте позже.",
  network: "Нет связи с сервером.",
};

// Сообщения об успехе ({email} — адрес)
var AUTH_TEXT = {
  en: {
    fail: "Something went wrong. Try again.",
    sent: "We sent a code to {email}. Check the spam folder too.",
    forgot: "If {email} has an account here, we sent a code to it. Check the spam folder too.",
    email_added: "The e-mail is added. Now set a password.",
    password_saved: "The password is saved. You can log in with your e-mail and this password.",
  },
  ru: {
    fail: "Что-то пошло не так. Попробуйте ещё раз.",
    sent: "Мы отправили код на {email}. Проверьте и папку «Спам».",
    forgot: "Если на {email} есть аккаунт, мы отправили на него код. Проверьте и папку «Спам».",
    email_added: "Почта добавлена. Теперь задайте пароль.",
    password_saved: "Пароль сохранён. Теперь можно входить по почте и этому паролю.",
  },
};

function auth_ru() {
  return typeof GAME_LANG !== "undefined" && GAME_LANG === "RU";
}

function auth_text(key, email) {
  return AUTH_TEXT[auth_ru() ? "ru" : "en"][key].replace("{email}", email || "");
}

function auth_error(data) {
  return (auth_ru() ? AUTH_ERRORS_RU : AUTH_ERRORS)[data.error] || auth_text("fail");
}

// Ответ с профилем и новым ключом → вошли (account_logged); done (ok, сообщение)
function auth_logged(done) {
  return function (data) {
    if (data.error || typeof data["key"] !== "string") { done(false, auth_error(data)); return; }
    account_logged(data, __PASSWORD_LOGIN__, data["key"]);
    done(true, "");
  };
}

// Код отправлен — { ok }; done (ok, сообщение)
function auth_sent(done, message) {
  return function (data) { done(!data.error, data.error ? auth_error(data) : message); };
}

function account_login_password(email, password, done) {
  api_post("login/password", { email: email, password: password }, auth_logged(done));
}

function account_register_code(email, done) {
  api_post("register/code", { email: email }, auth_sent(done, auth_text("sent", email)));
}

function account_register(email, code, password, done) {
  api_post("register", { email: email, code: code, password: password }, auth_logged(done));
}

function account_forgot(email, done) {
  api_post("password/forgot", { email: email },
    auth_sent(done, auth_text("forgot", email)));
}

function account_reset(email, code, password, done) {
  api_post("password/reset", { email: email, code: code, password: password }, auth_logged(done));
}

// Вход ключом starve_account: аккаунт оригинала импортирован к нам — API проверяет ключ у оригинала. Строка из закладки
// (pendingImport) после этого больше не нужна: импорт этого аккаунта уже был
function account_login_original(text, done) {
  api_post("login/original", { account: String(text) }, function (data) {
    if (!data.error) pendingImport = undefined;
    auth_logged(done)(data);
  });
}

// Профиль (вошёл): почта и пароль. Ответ — профиль: обновить окно (ui.login_restore_data)
function account_profile_post(path, body, done, message) {
  if (userId === undefined || userToken === undefined) { done(false, auth_error({ error: "session" })); return; }
  body.userid = String(userId);
  body.key = userToken;
  api_post(path, body, function (data) {
    if (data.error) { done(false, auth_error(data)); return; }
    if (data.ok) { done(true, message); return; }
    userData = data;
    ui.login_restore_data(data);
    done(true, message);
  });
}

function account_email_code(email, done) {
  account_profile_post("email/code", { email: email }, done, auth_text("sent", email));
}

function account_email_confirm(email, code, done) {
  account_profile_post("email/confirm", { email: email, code: code }, done, auth_text("email_added"));
}

function account_password_set(password, old, done) {
  account_profile_post("password/set", { password: password, old: old }, done, auth_text("password_saved"));
}

// Google: токен-клиент Google Identity Services — окно входа по клику на кнопку (канвас-кнопка ui, LOGIN_GOOGLE)
var googleTokenClient = undefined;

if (GOOGLE_CLIENT_ID) {
  var gsi = document.createElement("script");
  gsi.src = "https://accounts.google.com/gsi/client";
  gsi.async = true;
  document.getElementsByTagName("head")[0].appendChild(gsi);
}

function loginWithGoogle() {
  var g = window["google"];
  if (!GOOGLE_CLIENT_ID || !g || !g["accounts"] || !g["accounts"]["oauth2"]) return;
  if (!googleTokenClient)
    googleTokenClient = g["accounts"]["oauth2"]["initTokenClient"]({
      client_id: GOOGLE_CLIENT_ID,
      // email — почту API хранит с самого старта (владелец, 2026-11-26): по ней потом вход по паролю и сброс, если вход
      // Google выключат; Google в окне входа покажет «увидеть ваш адрес электронной почты»
      scope: "openid email profile",
      callback: function (response) {
        if (response && response["access_token"]) account_login(__GOOGLE_LOGIN__, response["access_token"]);
      },
    });
  googleTokenClient["requestAccessToken"]();
}

var ip = undefined;

var xsolla_options = {
  access_token: "ACCESS_TOKEN", //TODO use access token, received on previous step
  //"sandbox": true, //TODO please do not forget to remove this setting when going live
};

var s = document.createElement("script");
s["type"] = "text/javascript";
s["async"] = true;
s["src"] = "https://static.xsolla.com/embed/paystation/1.0.7/widget.min.js";
s["addEventListener"](
  "load",
  function (e) {
    window["XPayStationWidget"]["init"](xsolla_options);
    window["XPayStationWidget"]["on"]("status-done", claimBread);
  },
  false
);
var head = document.getElementsByTagName("head")[0];
head.appendChild(s);

//IF YOU HAVE A BUILT IN METHOD TO GRAB CLIENT IP, USE THAT INSTEAD

// Повторный вход по сохранённому ключу (как restore у нового клиента оригинала). Ключ не принят — забыть его;
// нет сети — оставить, попробуем при следующей загрузке
(function () {
  var s = session_load();
  if (!s) return;
  api_post("restore", { userid: s.i, key: s.k }, function (data) {
    if (data.error) {
      if (data.error === "session") session_clear();
      return;
    }
    account_logged(data, s.t, s.k);
  });
})();

function logout() {
  if (userId !== undefined && userToken !== undefined)
    api_post("logout", { userid: String(userId), key: userToken }, function () {});
  session_clear();

  // Reset account details
  userId = undefined;
  userToken = undefined;
  userLoginType = undefined;
  userData = undefined;
  ui.kit = 0;
  ui.bread = 0;
  ui.score = 0;
  ui.unlock_cosmetics();

  onUserLogout();
}

// Open xsolla popup
function openXsolla(amount) {
  if (!userId) return;

  var xhr = new XMLHttpRequest();

  xhr.open("GET", DB + "xsolla?userid=" + userId + "&item=" + amount);
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState == 4 && this.status == 200) {
      if (xhr.responseText !== "0") {
        xsolla_options["access_token"] = xhr.responseText;
        window["XPayStationWidget"]["init"](xsolla_options);
        window["XPayStationWidget"]["open"]();
      }
    }
  };

  xhr.send();
}

// Restore user data (or alternatively create a new account)
// Профиль: после входа он уже есть (account_logged), иначе — по сохранённому ключу (restore)
function getUserDetails(_callback) {
  if (userData) {
    _callback(userData);
    return;
  }
  var s = session_load();
  if (!s) return;
  api_post("restore", { userid: s.i, key: s.k }, function (data) {
    if (data.error) return;
    userData = data;
    _callback(data);
  });
}

// Импорт аккаунта оригинала (окно профиля, кнопка IMPORT FROM STARVE.IO): text — строка starve_account из localStorage
// starve.io. API сам берёт профиль у оригинала и переносит один раз (api/accounts.js, do_import). done (ok, сообщение)
var IMPORT_ERRORS = {
  format: "This is not the Starve.io account text. Copy it again.",
  facebook: "Only Starve.io accounts with Google login can be imported.",
  crowded: "Many players are importing right now. Try again in a minute.",
  done: "Your Starve.io account is already imported.",
  owner: "This Starve.io account belongs to another Google account. Log in here with the same Google account.",
  used: "This Starve.io account is already imported to another account.",
  key: "Starve.io did not accept this text. Log in on starve.io again and copy a new one.",
  original: "Starve.io does not answer. Try again later.",
  proxy: "The import is not available right now. Try again later.",
  data: "Starve.io sent unexpected data. Try again later.",
  busy: "The import is already running.",
  rate: "Too many attempts. Try again in a few minutes.",
  session: "Log in again, then import.",
  network: "No connection to the server.",
  fail: "The import failed.",
  ok: "Your Starve.io account is imported.",
};

// По-русски (язык игры — GAME_LANG, text/translate.js): «перенос аккаунта», не «импорт» (владелец, 2026-11-27)
var IMPORT_ERRORS_RU = {
  format: "Это не текст аккаунта Starve.io. Скопируйте его ещё раз.",
  facebook: "Перенести можно только аккаунт Starve.io со входом через Google.",
  crowded: "Сейчас аккаунты переносят многие игроки. Попробуйте через минуту.",
  done: "Ваш аккаунт Starve.io уже перенесён.",
  owner: "Этот аккаунт Starve.io привязан к другому аккаунту Google. Войдите здесь через тот же Google.",
  used: "Этот аккаунт Starve.io уже перенесён в другой аккаунт.",
  key: "Starve.io не принял этот текст. Войдите на starve.io заново и скопируйте новый.",
  original: "Starve.io не отвечает. Попробуйте позже.",
  proxy: "Перенос сейчас недоступен. Попробуйте позже.",
  data: "Starve.io прислал непонятные данные. Попробуйте позже.",
  busy: "Перенос уже идёт.",
  rate: "Слишком много попыток. Попробуйте через несколько минут.",
  session: "Войдите заново, потом переносите аккаунт.",
  network: "Нет связи с сервером.",
  fail: "Перенести аккаунт не удалось.",
  ok: "Ваш аккаунт Starve.io перенесён.",
};

function import_message(code) {
  var table = typeof GAME_LANG !== "undefined" && GAME_LANG === "RU" ? IMPORT_ERRORS_RU : IMPORT_ERRORS;
  return table[code] || table.fail;
}

// Закладка для импорта (букмарклет; владелец, 2026-11-26 — основной способ, ручной ввод через консоль — запасной): игрок
// перетаскивает кнопку из окна импорта на панель закладок, на starve.io (войдя там) жмёт её — закладка берёт там
// starve_account и открывает наш сайт со строкой после # (account_pending_import). Ключ не копируют руками и не вставляют в
// консоль. Часть после # браузер на сервер не шлёт (ни nginx, ни Cloudflare её не видят)
// lang — "ru" или "en" (окно профиля, по языку игры): на нём закладка пишет свои alert на starve.io
function account_import_link(lang) {
  var ru = lang === "ru";
  var notHere = ru ? "Откройте starve.io, войдите там в свой аккаунт и нажмите эту закладку ещё раз." : "Open starve.io, log in there and click this bookmark again.";
  var noAccount = ru ? "Сначала войдите в свой аккаунт на starve.io, потом нажмите эту закладку ещё раз." : "Log in to your account on starve.io first, then click this bookmark again.";
  var code = "(function(){" +
    "if(!/(^|\\.)starve\\.io$/.test(location.hostname)){alert(" + JSON.stringify(notHere) + ");return}" +
    "var s=null;try{s=localStorage.getItem('starve_account')}catch(e){}" +
    "if(!s){alert(" + JSON.stringify(noAccount) + ");return}" +
    "location.href=" + JSON.stringify(location.origin + "/#starve_import=") + "+encodeURIComponent(s)" +
    "})()";
  return "javascript:" + encodeURIComponent(code);
}

// Пришли закладкой: строку — из адреса сразу (остальное после #, например #character=, остаётся), ждёт входа; после входа
// (ui.login_restore_data) профиль откроется с заполненным полем. IMPORT игрок жмёт сам: чужая ссылка с чужой строкой
// не должна сама потратить его единственный импорт
var pendingImport = (function () {
  var m = /[#&]starve_import=([^&]*)/.exec(location.hash);
  if (!m) return undefined;
  var rest = location.hash.replace(/[#&]starve_import=[^&]*/, "").replace(/^&/, "#");
  try { history.replaceState(null, "", location.pathname + location.search + (rest.length > 1 ? rest : "")); } catch (e) {}
  var text;
  try { text = decodeURIComponent(m[1]).trim(); } catch (e) { return undefined; }
  return text.length > 0 && text.length <= 1000 ? text : undefined;   // как у API (original.js, parse_key)
})();

function account_pending_import() {
  var text = pendingImport;
  pendingImport = undefined;
  return text;
}

// Не вошёл, а пришёл закладкой: окно входа (views/login.js) предлагает войти этим аккаунтом оригинала, если он импортирован
function account_peek_pending_import() {
  return pendingImport;
}

function account_import(text, done) {
  if (userId === undefined || userToken === undefined) {
    done(false, import_message("session"));
    return;
  }
  api_post("import", { userid: String(userId), key: userToken, account: String(text) }, function (data) {
    if (data.error) {
      done(false, import_message(data.error));
      return;
    }
    userData = data;
    ui.login_restore_data(data);
    done(true, import_message("ok"));
  });
}

// Ask for server rebooting
function rebootServer() {
  var xhr = new XMLHttpRequest();

  xhr.open("GET", DB + "rebootServer?token=" + userToken + "&userid=" + userId);
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState === 4 && this.status === 200) {
      // Get next view
      if (xhr.responseText !== "0")
        location.href = document.getElementById("serverAddressInput").value;
    }
  };

  xhr.send();
}

// Send region preference
function regionPreference(region) {
  var xhr = new XMLHttpRequest();

  xhr.open(
    "GET",
    DB +
      "setRegion?token=" +
      userToken +
      "&userid=" +
      userId +
      "&region=" +
      region
  );
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState === 4 && this.status === 200) {
      // Get next view
      if (xhr.responseText !== "0") ui.select_subview(ui.__SERVER_DURATION__);
      else ui.select_subview(ui.__GAME__);
    }
  };

  xhr.send();
}

// Buy a spin round
function buySpin(spinId, bread) {
  // The spin is already used
  if (ui.spin > 0) return;

  // Can't buy a spin if no enough bread in the wallet
  if (ui.bread < bread) {
    ui.select_subview(ui.__BUY__);
    return;
  }

  // Init spin effect
  ui.spin = 2;
  ui.spin_effect = 0;
  ui.spin_target = 100;

  // API (api/shop.js, buy_spin; владелец, 2026-11-27): POST с ключом в теле, не GET с ключом в адресе, как у оригинала.
  // Ответ — как у оригинала { rand, type, id } и остаток хлеба; выпало новое, пока у игрока есть не всё этой редкости
  api_post("buySpin", { userid: String(userId), key: userToken, spin: spinId }, function (data) {
    if (data.error || typeof data.rand !== "number") { ui.spin = 0; return; }
    ui.play_spin(data.rand * Math.PI * 2, data.type, data.id);
    ui.bread = typeof data.bread === "number" ? data.bread : ui.bread - bread;
    if (ui.account_data) ui.account_data["bread"] = ui.bread;
  });
}

// Buy a name changer
// nickname, done — из окна профиля оригинала (ui.open_profile): done (true, имя) / done (false). Без них — старый
// канвас-диалог: имя из account_nickname_input
function buyNameChanger(nickname, done) {
  // Can't buy a name changer if no enough bread in the wallet
  if (ui.bread < 300 && ui.firstName > 0) {
    if (done) done(false);
    return;
  }

  if (nickname === undefined)
    nickname = document.getElementById("account_nickname_input").value;
  nickname = String(nickname).trim();
  document.getElementById("account_nickname_input").value = nickname;

  // The nickname is not authorized (как API: 1…16 знаков — поле профиля и ник в игре)
  if (nickname.length < 1 || Array.from(nickname).length > 16) {
    if (done) done(false);
    return;
  }

  // API (api/shop.js, change_name; владелец, 2026-11-27): первая смена — бесплатно, дальше 300 хлеба. POST с ключом в теле —
  // у оригинала был GET changeNickname?token=… с ключом в адресе
  api_post("changeNickname", { userid: String(userId), key: userToken, name: nickname }, function (data) {
    if (data.error || typeof data.name !== "string") { if (done) done(false); return; }
    if (typeof data.bread === "number") ui.bread = data.bread;
    ui.firstName = 1;
    if (ui.account_data) { ui.account_data["bread"] = ui.bread; ui.account_data["firstName"] = 1; }
    if (done) done(true, nickname);
    else ui.select_subview(ui.__PROFILE__);
  });
}

// Buy a starter kit
function buyKit(kitId, bread) {
  // Can't buy a kit if no enough bread in the wallet
  if (ui.bread < bread) {
    ui.select_subview(ui.__BUY__);
    return;
  }

  // Набор за хлеб (api/shop.js, buy_kit; владелец, 2026-11-27): 300 — 1 ч, 600 — 24 ч рюкзака и книги при каждом появлении;
  // купил, пока действует, — срок продлевается. Ответ — { kit: мс до конца, bread }
  api_post("buyKit", { userid: String(userId), key: userToken, kit: kitId }, function (data) {
    if (data.error || typeof data.kit !== "number") return;
    ui.bread = typeof data.bread === "number" ? data.bread : ui.bread - bread;
    if (ui.account_data) ui.account_data["bread"] = ui.bread;
    ui.kit = Date.now() + data.kit;
  });
}

// Claim user bread
function claimBread() {
  var xhr = new XMLHttpRequest();

  xhr.open("GET", DB + "claimBread?userid=" + userId);
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState == 4 && this.status == 200) {
      if (xhr.responseText !== "0") {
        var bread = Number(xhr.responseText);
        if (!isNaN(bread)) ui.bread = bread;
      }
    }
  };

  xhr.send();
}

// Get bread amount
function getBreadAndScore() {
  var xhr = new XMLHttpRequest();

  xhr.open("GET", DB + "getBreadAndScore?userid=" + userId);
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState == 4 && this.status == 200) {
      if (xhr.responseText !== "0") {
        var data = JSON.parse(xhr.responseText);
        var d = data["b"] - ui.bread;

        ui.bread = data["b"];
        ui.score = data["s"];
        ui.lvl = ui.level_formula(ui.score);
        ui.xp_dest = ui.xp_formula(ui.score);
        ui.xp = 0;

        document.getElementById("breadWonInner").innerHTML = "" + d;
      }
    }
  };

  xhr.send();
}

function sendCheat() {
  xhr.open("GET", DB + "getScore?userid=" + userId);
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState == 4 && this.status == 200) {
      if (xhr.responseText !== "0") var data = JSON.parse(xhr.responseText);
    }
  };

  xhr.send();
}

// Get leaderboard
function getLeaderboard(range, mode, sorted, season) {
  range = range === undefined ? ui.leaderboard_range : range;
  mode = mode === undefined ? ui.leaderboard_mode : mode;
  sorted = sorted === undefined ? ui.leaderboard_sorted : sorted;
  season = season === undefined ? ui.leaderboard_season : season;

  // Do not reload the leaderboard for nothing
  if (
    range === ui.leaderboard_range &&
    mode === ui.leaderboard_mode &&
    sorted === ui.leaderboard_sorted &&
    season === ui.leaderboard_season
  )
    return;

  ui.leaderboard_range = range;
  ui.leaderboard_mode = mode;
  ui.leaderboard_sorted = sorted;
  ui.leaderboard_season = season;

  if (ui.LEADERBOARD_SEASON1 === season) season = "0";
  else if (ui.LEADERBOARD_SEASON2 === season) season = "1";
  else if (ui.LEADERBOARD_SEASON3 === season) season = "2";
  else if (ui.LEADERBOARD_SEASON4 === season) season = "3";

  if (ui.LEADERBOARD_TOTAL === mode) mode = "total";
  else if (ui.LEADERBOARD_NORMAL === mode) mode = "normal";
  else if (ui.LEADERBOARD_ZOMBIE === mode) mode = "zombie";
  else if (ui.LEADERBOARD_VAMPIRE === mode) mode = "vampire";
  else if (ui.LEADERBOARD_FOREST === mode) mode = "forest";

  if (ui.LEADERBOARD_ALL === range) range = "all";
  if (ui.LEADERBOARD_WEEK === range) range = "week";
  if (ui.LEADERBOARD_TODAY === range) range = "today";

  if (ui.LEADERBOARD_KILL === sorted) sorted = "kill";
  else if (ui.LEADERBOARD_SCORE === sorted) sorted = "score";
  else if (ui.LEADERBOARD_TIME === sorted) sorted = "time";

  var xhr = new XMLHttpRequest();

  xhr.open(
    "GET",
    DB +
      "leaderboard?range=" +
      range +
      "&mode=" +
      mode +
      "&sort=" +
      sorted +
      "&season=" +
      season
  );
  xhr.setRequestHeader("Content-Type", "application/x-www-form-urlencoded");

  xhr.onreadystatechange = function () {
    if (this.readyState == 4 && this.status == 200) {
      if (xhr.responseText !== "0") {
        var data = JSON.parse(xhr.responseText);
        var leaderboard = "";
        for (var i = 0; i < data.length; i++) {
          line = data[i];
          var nickname = line[1];
          if (nickname.indexOf("Starver#") === -1)
            nickname = window["decodeURIComponent"](
              window["escape"](window["atob"](nickname))
            );
          leaderboard += '<div class="lineLeaderboard">';
          leaderboard += '<div class="rank">';
          leaderboard += i + 1 + "";
          leaderboard += "</div>";
          leaderboard += '<div class="name">';
          leaderboard += Utils.escape_html(String(nickname));   // ник — не HTML
          leaderboard += "</div>";
          leaderboard += '<div class="lvl">';
          leaderboard += ui.level_formula(line[6]) + 1 + "";
          leaderboard += "</div>";
          leaderboard += '<div class="kills">';
          leaderboard += line[5] + "";
          leaderboard += "</div>";
          leaderboard += '<div class="time">';
          leaderboard += line[4] + "";
          leaderboard += "</div>";
          leaderboard += '<div class="score">';
          leaderboard += line[3] + "";
          leaderboard += "</div>";
          leaderboard += "</div>";
        }

        document.getElementById("leaderboard").innerHTML = leaderboard;
      }
    }
  };

  xhr.send();
}

// Логи клавиш и мыши («КНОПКА … БЫЛА НАЖАТА / ОТПУЩЕНА», TIME) — отладка владельца, убраны (Roadmap, этап 2, п. 3; 2026-11-27)