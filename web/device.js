/**
 * @file
 * The page a phone opens from the scanned code (device.html): starts the launcher as a mirror of the app that runs on
 * the computer (apps/ui/launcher/Mirror.cpp), tells the person how the connection is, and fits the canvas to what they see of
 * the page. The code's secret is after the address's `#`, which no browser sends: it is taken out of the address bar
 * before anything else runs, given to the program once, and kept nowhere. The ticket the program gets for later visits
 * stays in this origin's own storage.
 */
"use strict";

/**
 * What the page says, by the person's language: a title and a text for each state of the connection, and the words of
 * its own controls.
 */
const mirrorTexts = {
	en: {
		connecting: ["Connecting…", "Opening the app from your computer."],
		expired: ["Scan a new code", "This code was used or has expired. On your computer, choose “New code” and scan it."],
		lost: ["Disconnected, trying again…", "Keep this page open, on the same network as your computer."],
		failed: ["The app can't open here", ""],
		unsupported: ["This browser can't run the app", "It has no WebGL 2. Update it, or open the code in another browser."],
		handed: ["Opening in AffrescoUI…", "If nothing opened, AffrescoUI isn't on this device: scan a new code to use the app here."],
		app: "Open in AffrescoUI",
		more: "This page",
		offer: "Continue at the computer",
		offered: "Your computer asks whether to go on from here.",
		nothing: "There is nothing to continue yet.",
		whole: "Whole app",
	},
	es: {
		connecting: ["Conectando…", "Abriendo la app de tu ordenador."],
		expired: ["Escanea otro código", "Este código ya se usó o ha caducado. En el ordenador, elige «Otro código» y escanéalo."],
		lost: ["Sin conexión, reintentando…", "Deja esta página abierta, en la misma red que tu ordenador."],
		failed: ["La app no se puede abrir aquí", ""],
		unsupported: ["Este navegador no puede ejecutar la app", "No tiene WebGL 2. Actualízalo o abre el código en otro navegador."],
		handed: ["Abriendo en AffrescoUI…", "Si no se abrió nada, AffrescoUI no está en este dispositivo: escanea otro código para usar la app aquí."],
		app: "Abrir en AffrescoUI",
		more: "Esta página",
		offer: "Continuar en el ordenador",
		offered: "Tu ordenador pregunta si quieres seguir desde aquí.",
		nothing: "Todavía no hay nada que continuar.",
		whole: "Toda la app",
	},
	fr: {
		connecting: ["Connexion…", "Ouverture de l’app de votre ordinateur."],
		expired: ["Scannez un autre code", "Ce code a déjà servi ou a expiré. Sur l’ordinateur, choisissez « Autre code » et scannez-le."],
		lost: ["Déconnecté, nouvel essai…", "Gardez cette page ouverte, sur le même réseau que votre ordinateur."],
		failed: ["L’app ne peut pas s’ouvrir ici", ""],
		unsupported: ["Ce navigateur ne peut pas lancer l’app", "Il n’a pas WebGL 2. Mettez-le à jour, ou ouvrez le code dans un autre navigateur."],
		handed: ["Ouverture dans AffrescoUI…", "Si rien ne s’est ouvert, AffrescoUI n’est pas sur cet appareil : scannez un autre code pour utiliser l’app ici."],
		app: "Ouvrir dans AffrescoUI",
		more: "Cette page",
		offer: "Continuer sur l’ordinateur",
		offered: "Votre ordinateur demande s’il faut continuer à partir d’ici.",
		nothing: "Il n’y a encore rien à continuer.",
		whole: "Toute l’app",
	},
};

/** Where the ticket is kept: under the computer's address, as another computer has a ticket of its own. */
const mirrorTicketKey = "affrescoui.ticket." + location.host;

/**
 * The page's language, one of mirrorTexts'.
 * @return {string} "en", "es" or "fr".
 */
function mirrorLanguage() {
	for (const tag of navigator.languages || []) {
		const language = tag.slice(0, 2).toLowerCase();
		if (Object.hasOwn(mirrorTexts, language)) return language;
	}
	return "en";
}

/**
 * The page's words, in its language.
 * @return {object} One of mirrorTexts.
 */
function mirrorWords() {
	return mirrorTexts[document.documentElement.lang] || mirrorTexts.en;
}

/**
 * Tells the person how the connection is; "open" shows the app alone.
 * @param {string} state One of mirrorTexts' states, or "open".
 * @param {string} detail What to say in the text's place; may be empty.
 */
function mirrorShow(state, detail) {
	const panel = document.getElementById("state");
	panel.dataset.state = state;
	if (state === "open") panel.classList.add("over"); // from now on a lost connection is a line over the app
	else if (state !== "lost") panel.classList.remove("over");
	const app = panel.classList.contains("over");
	document.getElementById("canvas-container").inert = !app; // covered: a screen reader reads what covers it
	document.getElementById("page-menu").hidden = state !== "open" || !window.Module._affresco_mirror_offer;
	if (state === "open") return;
	const [title, text] = mirrorWords()[state] || ["", ""];
	document.getElementById("state-title").textContent = title;
	document.getElementById("state-text").textContent = detail || text;
}

/** How long a notice stays, in milliseconds. */
const mirrorNoticeTime = 7000;

/** Where a notice waits while the page starts again: gone with the tab. */
const mirrorNoticeKey = "affrescoui.notice";

/** The timer that takes the notice away. */
let mirrorNoticeTimer = 0;

/**
 * Says something in passing over the app, which stays usable under it.
 * @param {string} text The sentence, from the app's home: text, never markup.
 */
function mirrorNotice(text) {
	const notice = document.getElementById("notice");
	notice.textContent = text;
	notice.hidden = false;
	clearTimeout(mirrorNoticeTimer);
	mirrorNoticeTimer = setTimeout(() => { notice.hidden = true; }, mirrorNoticeTime);
}

/** Starts the page again; a notice still shown is shown on. */
function mirrorRestart() {
	const notice = document.getElementById("notice");
	try {
		if (!notice.hidden) sessionStorage.setItem(mirrorNoticeKey, notice.textContent);
	} catch {
		// a browser that keeps nothing: the notice goes
	}
	location.reload();
}

/** Shows the notice left by the page before this one, if it started this one. */
function mirrorNoticeAgain() {
	try {
		const text = sessionStorage.getItem(mirrorNoticeKey);
		sessionStorage.removeItem(mirrorNoticeKey);
		if (text) mirrorNotice(text);
	} catch {
		// nothing kept
	}
}

/**
 * The ticket kept from an earlier visit.
 * @return {string} It, or "" if there is none or the browser keeps nothing (a private window).
 */
function mirrorTicket() {
	try {
		return localStorage.getItem(mirrorTicketKey) || "";
	} catch {
		return "";
	}
}

/**
 * Keeps the ticket for the next visit.
 * @param {string} ticket The ticket; "" forgets it.
 */
function mirrorKeep(ticket) {
	try {
		if (ticket) localStorage.setItem(mirrorTicketKey, ticket);
		else localStorage.removeItem(mirrorTicketKey);
	} catch {
		// Nothing is kept: the next visit scans a code again
	}
}

/**
 * Whether the computer still gives out this page.
 * @return {Promise<boolean>} The answer, after 5 seconds at most.
 */
async function mirrorReachable() {
	try {
		const answer = await fetch(location.pathname, { cache: "no-store", signal: AbortSignal.timeout(5000) });
		return answer.ok;
	} catch {
		return false;
	}
}

/** Fits the canvas to the part of the page the person sees: turned, or with the keyboard or the browser's bars over it. */
function mirrorFit() {
	const seen = window.visualViewport;
	if (!seen) return; // the style's 100% it is
	const container = document.getElementById("canvas-container");
	container.style.transform = `translate(${seen.offsetLeft}px, ${seen.offsetTop}px)`;
	container.style.width = `${seen.width}px`;
	container.style.height = `${seen.height}px`;
}

/** Tells the program that the person looks at the page again, or that the network is back: it connects at once. */
function mirrorWake() {
	const woken = window.Module && window.Module._affresco_mirror_woken;
	if (woken && document.visibilityState === "visible") woken();
}

/**
 * Where the app is shown as elements of the page instead of drawn, when the address asks for it: "?view=html", whole.
 * @return {Promise<object|undefined>} What the program works on (view.js); undefined for a drawn app.
 */
async function mirrorView() {
	if (location.search !== "?view=html") return undefined;
	const style = document.createElement("link");
	style.rel = "stylesheet";
	style.href = mirrorFile("view.css");
	document.head.append(style);
	return (await import("./" + mirrorFile("view.js"))).pageIn(document.getElementById("canvas-container"));
}

/**
 * Starts the program as a mirror.
 * @param {string} opened The page's address as it was opened.
 */
async function mirrorStart(opened) {
	document.documentElement.lang = mirrorLanguage();
	mirrorShow("connecting", "");
	mirrorMenu();
	const page = await mirrorView();
	if (!page && !document.createElement("canvas").getContext("webgl2")) return mirrorShow("unsupported", "");
	mirrorFit();
	window.visualViewport?.addEventListener("resize", mirrorFit);
	window.visualViewport?.addEventListener("scroll", mirrorFit);
	document.addEventListener("visibilitychange", mirrorWake);
	window.addEventListener("pageshow", mirrorWake);
	window.addEventListener("online", mirrorWake);
	// The app takes every touch: no menu, no page zoom of Safari's own
	document.addEventListener("contextmenu", (event) => event.preventDefault());
	document.addEventListener("gesturestart", (event) => event.preventDefault());
	if (new URL(opened).hash) mirrorOfferApp(opened);
	window.Module = {
		canvas: document.getElementById("canvas"),
		page,
		locateFile: mirrorFile,
		noInitialRun: true, // mirrorRun() decides
		onRuntimeInitialized: mirrorRun,
		mirrorPage: {
			// Read once, to connect with it; the program empties it then
			get address() {
				mirrorEndOffer();
				return opened;
			},
			set address(left) { opened = left; },
			ticket: mirrorTicket,
			keep: mirrorKeep,
			show: mirrorShow,
			notice: mirrorNotice,
			part: mirrorPart,
			title: (name) => { document.title = name; },
			restart: mirrorRestart,
			reachable: mirrorReachable,
		},
		print: (text) => console.log(text),
		printErr: (text) => console.warn(text),
		onAbort: () => mirrorHanded || mirrorShow("failed", ""),
	};
	mirrorNoticeAgain();
	mirrorLoad();
}

/** The person opened the app in AffrescoUI instead: this page connects no more, as the code is the other's. */
let mirrorHanded = false;

/**
 * Offers to open the app in AffrescoUI, installed on this device, while the program downloads. Only then is the code
 * the address holds unspent: it is gone from here once the page connects with it, or gives it away.
 * @param {string} opened The page's address as it was opened, with its code.
 */
function mirrorOfferApp(opened) {
	const link = document.getElementById("state-app");
	link.href = "affrescoui" + opened.slice(opened.indexOf(":")).replace("?view=html", "");
	link.textContent = mirrorWords().app;
	link.hidden = false;
	link.addEventListener("click", () => {
		mirrorHanded = true;
		mirrorShow("handed", "");
		setTimeout(mirrorEndOffer, 0); // once the browser has followed it
	});
}

/** Takes the offer back: its code is spent. */
function mirrorEndOffer() {
	const link = document.getElementById("state-app");
	link.hidden = true;
	link.removeAttribute("href");
}

/** Runs the program, once it is here. */
function mirrorRun() {
	if (!mirrorHanded) window.Module.callMain(["--mirror"]);
}

/**
 * Shows or hides the page's own choices, over the app's edge.
 * @param {boolean} shown Whether they show.
 */
function mirrorChoices(shown) {
	document.getElementById("page-choices").hidden = !shown;
	document.getElementById("page-more").setAttribute("aria-expanded", String(shown));
}

/** Prepares the page's own choices: to go on at the computer from here, and to see the whole app when a part shows. */
function mirrorMenu() {
	const words = mirrorWords(), more = document.getElementById("page-more");
	more.setAttribute("aria-label", words.more);
	const choose = (id, text, act) => {
		const button = document.getElementById(id);
		button.textContent = text;
		button.addEventListener("click", () => {
			mirrorChoices(false);
			act();
		});
	};
	choose("page-offer", words.offer, () => {
		mirrorNotice(window.Module._affresco_mirror_offer() ? words.offered : words.nothing);
	});
	choose("page-whole", words.whole, () => window.Module._affresco_mirror_leave_part());
	more.addEventListener("click", () => mirrorChoices(document.getElementById("page-choices").hidden));
	// A touch of the app, or Escape, puts them away
	document.addEventListener("pointerdown", (event) => {
		if (!document.getElementById("page-menu").contains(event.target)) mirrorChoices(false);
	}, true);
	document.getElementById("page-menu").addEventListener("keydown", (event) => {
		event.stopPropagation(); // the app has no part in it
		if (event.key !== "Escape") return;
		mirrorChoices(false);
		more.focus();
	});
}

/**
 * The computer sent one part of the app, or the whole of it.
 * @param {string} name The part's name; "" for the whole app.
 */
function mirrorPart(name) {
	document.getElementById("page-whole").hidden = name === "";
}

/**
 * Where a file of the program is: under a name of its contents, which the site's pages share.
 * @param {string} name Its plain name.
 * @return {string} Its address.
 */
function mirrorFile(name) {
	const file = JSON.parse(document.body.dataset.files)[name]?.[0] ?? name;
	if (/["&<>:/\\]/.test(file)) throw new Error("a file's name is only a name"); // never markup, nor another place
	return file;
}

/** Loads the program, again every few seconds while the computer can't be reached. */
function mirrorLoad() {
	const script = document.createElement("script");
	script.src = mirrorFile("affrescoui_launcher.js");
	script.onerror = () => {
		script.remove();
		if (mirrorHanded) return;
		mirrorShow("lost", "");
		setTimeout(mirrorLoad, 3000);
	};
	document.body.appendChild(script);
}

{
	const opened = location.href;
	if (location.hash) history.replaceState(null, "", location.pathname + location.search);
	mirrorStart(opened).catch(() => mirrorShow("failed", ""));
}
