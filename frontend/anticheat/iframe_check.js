function reloadIframe () {

	try {
		// Is loaded inside iframe
		if (window.self !== window.top) {

			loaded = Cookies.get ("inIframe");

			// We already reloaded the page
			if (loaded)
				Cookies.remove ("inIframe");
			else {
				Cookies.set ("inIframe", "1");
				// Reload the page (у оригинала — на starve.io; у нас — свой сайт, владелец, 2026-11-27: ссылок на оригинал нет)
				location.href = location.origin + "/";
			}
		}

	} catch (e) {}
}

reloadIframe ();
