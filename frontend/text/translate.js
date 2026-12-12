var LANG = [];

for (var i = 0 ; i < COUNTER ; i++)
	LANG[i] = "";

var DIE = [];

$('.md-languages').on('click', function(){
	$(this).toggleClass('active')
})

$('.md-languages ul li').on('click', function () {

	var v = $(this).text ();
	if (v === "English") set_english ();
	else if (v === "Français") set_french ();
	else if (v === "Deutsch") set_german ();
	else if (v === "Español") set_spanish ();
	else if (v === "Português") set_portuguese ();
	else if (v === "Русский") set_russian ();
	else if (v === "Polski") set_polish ();

	// Reset the tooltips system
	INFO_BOX = [];

	// Reset the build mode indicator
	user.craft.label = [];

	$('.md-languages ul li').removeClass('active');
	$(this).addClass('active');
	$('.md-languages label button').text(v)
	// Выбор запоминается (владелец, 2026-11-27: переключал на английский — после перезагрузки опять русский; у оригинала
	// выбор не сохранялся, язык каждый раз — по браузеру)
	try { localStorage.setItem ("starve_lang", v); } catch (e) {}
});

/* Текущий язык игры — для HTML-окон, которые LANG не берут (профиль: перенос аккаунта по-русски; владелец, 2026-11-27).
 * Ставят сами set_* — и при выборе в меню, и при загрузке (views/loader.js: set_english, потом next_lang) */
var GAME_LANG = "EN";
(function () {
	function mark (set, code) { return function () { GAME_LANG = code; return set.apply (this, arguments); }; }
	set_english    = mark (set_english, "EN");
	set_french     = mark (set_french, "FR");
	set_german     = mark (set_german, "DE");
	set_spanish    = mark (set_spanish, "SP");
	set_portuguese = mark (set_portuguese, "PT");
	set_russian    = mark (set_russian, "RU");
	set_polish     = mark (set_polish, "PL");
})();

/* Язык браузера (по первым двум буквам: у Firefox и части Chrome — «ru-RU», а не «ru») — только для раскладки по умолчанию
 * (ui.js: французам AZERTY). Язык интерфейса по нему больше не выбирается (владелец, 2026-11-27: «по стандарту английский, а
 * переключить на русский можно»; у оригинала угадывался по браузеру) */
var BROWSER_LANG = "EN";
var userlang = navigator.language || navigator.userLanguage;
switch (String (userlang || "").slice (0, 2).toLowerCase ()) {

	case "ru" : BROWSER_LANG = "RU"; break;
	case "en" : BROWSER_LANG = "EN"; break;
	case "es" : BROWSER_LANG = "SP"; break;
	case "fr" : BROWSER_LANG = "FR"; break;
	case "pl" : BROWSER_LANG = "PL"; break;
	case "de" : BROWSER_LANG = "DE"; break;
	case "pt" : BROWSER_LANG = "PT"; break;

}

/* Язык интерфейса: английский, пока игрок сам не выберет другой в меню (выбор — ниже, starve_lang) */
var lang = "EN";

/* Язык, выбранный в меню раньше (starve_lang — название, как в списке); не выбирал — английский */
(function () {
	var saved = null;
	try { saved = localStorage.getItem ("starve_lang"); } catch (e) {}
	var BY_NAME = { "English" : "EN", "Français" : "FR", "Deutsch" : "DE", "Español" : "SP", "Português" : "PT", "Русский" : "RU", "Polski" : "PL" };
	if (saved && BY_NAME.hasOwnProperty (saved)) lang = BY_NAME[saved];
})();

var next_lang;

if (lang === "FR") {
	$('.md-languages label button').text("Français")
	next_lang = set_french;

} else if (lang === "PL") {
	$('.md-languages label button').text("Polski")
	next_lang = set_polish;

} else if (lang === "PT") {
	$('.md-languages label button').text("Português")
	next_lang = set_portuguese;
//else if (lang === "IT")
//	set_italian ();

} else if (lang === "SP") {
	$('.md-languages label button').text("Español")
	next_lang = set_spanish;

} else if (lang === "RU") {
	$('.md-languages label button').text("Русский")
	next_lang = set_russian;

} else if (lang === "DE") {
	$('.md-languages label button').text("Deutsch")
	next_lang = set_german;

} else {
	$('.md-languages label button').text("English")
	next_lang = set_english;
}