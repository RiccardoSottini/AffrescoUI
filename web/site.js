/**
 * @file
 * Starts an app of the site in its page (web/README.md): the Launcher in index.html, an example in a page of its own.
 * What it starts comes from the page's own <body>, written by tools/web/site.py, and never from the page's address.
 * It shows the loading over the app, puts the app's files where the program reads them, keeps what the app saves in this
 * browser, and takes the person from one app's page to another's.
 */
"use strict";

/** What the page says, by the person's language: a title ("" keeps the app's name) and a text for each state. */
const siteTexts = {
	en: {
		loading: ["", "Loading…"],
		failed: ["The app can't open here", "Reload the page to try again."],
		unsupported: ["This browser can't run the app", "It has no WebGL 2. Update it, or open the page in another browser."],
		framed: ["Open this app in a page of its own", ""],
		home: "All apps",
		reset: "Open it as new, without what was saved here",
		elsewhere: "This app is open in another tab: what you change here isn't kept.",
		unsaved: "This browser keeps nothing for this page: what you change goes when you leave it.",
	},
	es: {
		loading: ["", "Cargando…"],
		failed: ["La app no se puede abrir aquí", "Vuelve a cargar la página para intentarlo otra vez."],
		unsupported: ["Este navegador no puede ejecutar la app", "No tiene WebGL 2. Actualízalo o abre la página en otro navegador."],
		framed: ["Abre esta app en su propia página", ""],
		home: "Todas las apps",
		reset: "Abrirla como nueva, sin lo guardado aquí",
		elsewhere: "Esta app está abierta en otra pestaña: lo que cambies aquí no se guarda.",
		unsaved: "Este navegador no guarda nada de esta página: lo que cambies se pierde al salir.",
	},
	fr: {
		loading: ["", "Chargement…"],
		failed: ["L’app ne peut pas s’ouvrir ici", "Rechargez la page pour réessayer."],
		unsupported: ["Ce navigateur ne peut pas lancer l’app", "Il n’a pas WebGL 2. Mettez-le à jour, ou ouvrez la page dans un autre navigateur."],
		framed: ["Ouvrez cette app dans sa propre page", ""],
		home: "Toutes les apps",
		reset: "L’ouvrir comme neuve, sans ce qui est enregistré ici",
		elsewhere: "Cette app est ouverte dans un autre onglet : ce que vous changez ici n’est pas gardé.",
		unsaved: "Ce navigateur ne garde rien pour cette page : ce que vous changez disparaît en la quittant.",
	},
};

/** The Launcher's name among the site's apps: its page is index.html. */
const siteHome = "launcher";

/** How long a notice stays, in milliseconds. */
const siteNoticeTime = 8000;

/** How often what the app saved is kept, in milliseconds, besides when the person leaves the page. */
const siteSaveTime = 4000;

/** The longest wait for the browser's storage before the app opens without it, in milliseconds. */
const siteStorageTime = 4000;

/**
 * The page's language, one of siteTexts'.
 * @return {string} "en", "es" or "fr".
 */
function siteLanguage() {
	for (const tag of navigator.languages || []) {
		const language = tag.slice(0, 2).toLowerCase();
		if (Object.hasOwn(siteTexts, language)) return language;
	}
	return "en";
}

/**
 * The page's words in its language.
 * @return {object} One of siteTexts' members.
 */
function siteWords() {
	return siteTexts[document.documentElement.lang];
}

/**
 * Shows how the app is over its place; "open" shows the app alone.
 * @param {string} state "loading", "failed", "unsupported", "framed" or "open".
 * @param {string} detail What to say in the text's place, as text; may be empty.
 */
function siteShow(state, detail) {
	const cover = document.getElementById("state");
	if (cover.dataset.state === "failed") return; // the first reason is the one that explains
	cover.dataset.state = state;
	cover.hidden = state === "open";
	if (state === "open") {
		document.getElementById("canvas")?.focus({ preventScroll: true }); // none in a page shown as elements
		return;
	}
	const [title, text] = siteWords()[state];
	if (title) document.getElementById("state-title").textContent = title;
	document.getElementById("state-text").textContent = detail || text;
	document.getElementById("progress").hidden = state !== "loading";
	const link = document.getElementById("state-link");
	link.textContent = siteWords().home;
	link.hidden = state !== "failed" || document.body.dataset.app === siteHome;
	if (state === "framed") {
		link.textContent = document.title;
		link.href = location.href;
		link.target = "_blank";
		link.rel = "noopener";
		link.hidden = false;
	}
}

/** The timer that takes the notice away. */
let siteNoticeTimer = 0;

/**
 * Says something in passing over the app, which stays usable under it.
 * @param {string} text The sentence.
 */
function siteNotice(text) {
	const notice = document.getElementById("notice");
	notice.textContent = text;
	notice.hidden = false;
	clearTimeout(siteNoticeTimer);
	siteNoticeTimer = setTimeout(() => { notice.hidden = true; }, siteNoticeTime);
}

/**
 * Waits for a promise, but no longer than a time.
 * @param {Promise} promise The promise.
 * @param {number} milliseconds The longest wait.
 * @return {Promise} Its outcome, or a rejection once the time is over.
 */
function siteWithin(promise, milliseconds) {
	return Promise.race([promise, new Promise((resolve, reject) => {
		setTimeout(() => reject(new Error("it took too long")), milliseconds);
	})]);
}

/**
 * What the app saves, kept in this browser under the app's own name: a folder of the program's file system whose copy is
 * in the browser's IndexedDB. An app gets its own folder only. One tab at a time keeps it; a second one, or a browser that
 * keeps nothing (a private window), opens the app without.
 */
class SiteStorage {
	/**
	 * Names the app's folder.
	 * @param {string} app The app's name.
	 */
	constructor(app) {
		this.folder = "/storage/" + app;
		this.name = "affrescoui." + app;
		this.kept = false; // whether the folder is this tab's to keep
		this.saving = null; // the copy being written, a promise
		this.again = false; // whether to write once more after it
	}

	/**
	 * Takes the folder for this tab, for as long as the page is open.
	 * @return {Promise<boolean>} Whether no other tab has it.
	 */
	claim() {
		if (!navigator.locks) return Promise.resolve(true); // an address that isn't secure: nothing can tell
		return new Promise((resolve) => {
			const waiting = new AbortController();
			setTimeout(() => waiting.abort(), 1000); // a page just left, or reloaded, takes a moment to let go
			navigator.locks.request(this.name, { signal: waiting.signal }, () => {
				resolve(true);
				return new Promise(() => {}); // held until the page goes
			}).catch(() => resolve(false));
		});
	}

	/**
	 * Makes the folder and brings back what was kept, before the program starts.
	 * @param {Promise<boolean>} claimed What claim() gave.
	 * @return {Promise<void>} Done; it never fails, as the app opens all the same.
	 */
	async open(claimed) {
		const { FS, IDBFS } = window.Module;
		FS.mkdirTree(this.folder);
		if (!await claimed) return siteNotice(siteWords().elsewhere);
		try {
			FS.mount(IDBFS, {}, this.folder);
			await siteWithin(new Promise((resolve, reject) => {
				FS.syncfs(true, (error) => { if (error) reject(error); else resolve(); });
			}), siteStorageTime);
			this.kept = true;
		} catch (error) {
			console.warn("Nothing is kept in this browser:", error);
			FS.unmount(this.folder);
			siteNotice(siteWords().unsaved);
			return;
		}
		setInterval(() => { if (document.visibilityState === "visible") this.save(); }, siteSaveTime);
		document.addEventListener("visibilitychange", () => this.save());
		window.addEventListener("pagehide", () => this.save());
	}

	/**
	 * Writes what changed in the folder. The program doesn't run while the files are read, so the copy is of one moment.
	 * @return {Promise<void>} Done, or given up with a notice (the browser's storage is full).
	 */
	save() {
		if (!this.kept) return Promise.resolve();
		if (this.saving) {
			this.again = true;
			return this.saving;
		}
		this.saving = new Promise((resolve) => {
			window.Module.FS.syncfs(false, (error) => {
				this.saving = null;
				if (error) {
					console.warn("What changed couldn't be kept in this browser:", error);
					this.kept = false;
					siteNotice(siteWords().unsaved);
				}
				const again = this.again;
				this.again = false;
				if (again) this.save().then(resolve);
				else resolve();
			});
		});
		return this.saving;
	}

	/** Forgets what was kept, then opens the app again. */
	reset() {
		this.kept = false;
		const asked = indexedDB.deleteDatabase(this.folder);
		asked.onsuccess = asked.onerror = asked.onblocked = () => location.reload();
	}
}

/**
 * A file of the site's, whole.
 * @param {string} name Its name.
 * @return {Promise<Uint8Array>} Its bytes.
 */
async function siteFile(name) {
	const answer = await fetch(name, { credentials: "same-origin" });
	if (!answer.ok) throw new Error(`${name}: ${answer.status} ${answer.statusText}`);
	return new Uint8Array(await answer.arrayBuffer());
}

/**
 * Puts an app's files where the program reads them. A package (tools/web/site.py) is the length of its list, four bytes,
 * the list as JSON ([[path, bytes], ...]), then the files one after the other.
 * @param {Uint8Array} bytes The package.
 */
function siteUnpack(bytes) {
	const { FS } = window.Module;
	const length = new DataView(bytes.buffer, bytes.byteOffset).getUint32(0, true);
	const list = JSON.parse(new TextDecoder().decode(bytes.subarray(4, 4 + length)));
	let at = 4 + length;
	for (const [path, size] of list) {
		const file = "/assets/" + path;
		FS.mkdirTree(file.slice(0, file.lastIndexOf("/")));
		FS.writeFile(file, bytes.subarray(at, at + size));
		at += size;
	}
	if (at !== bytes.length) throw new Error("the app's files are not whole");
}

/**
 * Compiles the program while it arrives, telling how far it is.
 * @param {string} name The program's file.
 * @param {Promise<Response>} arriving It, on its way.
 * @param {number} size Its size, uncompressed.
 * @param {object} imports What the program calls in the page.
 * @return {Promise<WebAssembly.WebAssemblyInstantiatedSource>} The program.
 */
async function siteCompile(name, arriving, size, imports) {
	const answer = await arriving;
	if (!answer.ok) throw new Error(`${name}: ${answer.status} ${answer.statusText}`);
	siteCount(answer.clone(), size).catch(() => {}); // only the bar misses it
	try {
		return await WebAssembly.instantiateStreaming(answer, imports);
	} catch (error) {
		if (!(error instanceof TypeError)) throw error;
		return WebAssembly.instantiate(await siteFile(name), imports); // the server doesn't call it application/wasm
	}
}

/**
 * Follows a file as it arrives, in the page's progress bar.
 * @param {Response} answer The file.
 * @param {number} size Its size.
 * @return {Promise<void>} The end of it.
 */
async function siteCount(answer, size) {
	const bar = document.getElementById("progress");
	const reader = answer.body.getReader();
	for (let had = 0; ;) {
		const { done, value } = await reader.read();
		if (done) break;
		had += value.length;
		bar.value = Math.min(had / size, 1);
	}
	bar.removeAttribute("value"); // from here on, no one knows how long it takes
}

/** Fits the canvas to the part of the page the person sees: turned, or with the keyboard or the browser's bars over it. */
function siteFit() {
	const seen = window.visualViewport;
	const container = document.getElementById("canvas-container");
	container.style.transform = `translate(${seen.offsetLeft}px, ${seen.offsetTop}px)`;
	container.style.width = `${seen.width}px`;
	container.style.height = `${seen.height}px`;
}

/** What the address ends with for the app to be shown as the page's elements (web/view.js) in place of a canvas. */
const siteElementsQuery = "?view=html";

/**
 * Whether the page shows its app as elements. The address is only ever compared with that one ending, whole.
 * @return {boolean} Whether it does.
 */
function siteElements() {
	return location.search === siteElementsQuery;
}

/**
 * The name one of the site's files has, once it is only that: never markup, nor another place.
 * @param {object} files The site's files (siteLoad()).
 * @param {string} name Its plain name.
 * @return {string} Its name in the site.
 */
function siteNamed(files, name) {
	const file = files[name][0];
	if (/["&<>:/\\]/.test(file)) throw new Error("a file's name is only a name");
	return file;
}

/**
 * Brings what shows an app as elements: its script and its style.
 * @param {object} files The site's files (siteLoad()).
 * @return {Promise<object>} What the program calls to make them, its Module's `page`.
 */
async function siteView(files) {
	const style = document.createElement("link");
	style.rel = "stylesheet";
	style.href = siteNamed(files, "view.css");
	document.head.append(style);
	const { pageIn } = await import("./" + siteNamed(files, "view.js"));
	return pageIn(document.getElementById("canvas-container"));
}

/**
 * Goes to another app's page, once what this one saved is kept.
 * @param {SiteStorage} storage This app's.
 * @param {string} app The other app's name.
 * @param {boolean} tab Whether in a new tab.
 * @return {boolean} Whether the site has that app.
 */
function siteOpen(storage, app, tab) {
	if (!document.body.dataset.apps.split(" ").includes(app)) return false;
	const address = (app === siteHome ? "index.html" : app + ".html") + (siteElements() ? siteElementsQuery : "");
	if (tab) window.open(address, "_blank", "noopener");
	else siteWithin(storage.save(), 500).catch(() => {}).then(() => location.assign(address));
	return true;
}

/**
 * Says that the app can't open, and offers to open it as new, as something kept in this browser may be why.
 * @param {string} why Why.
 * @param {SiteStorage} storage The app's.
 */
function siteFailed(why, storage) {
	siteShow("failed", why);
	if (!storage.kept || document.getElementById("reset")) return;
	const reset = document.createElement("button");
	reset.id = "reset";
	reset.type = "button";
	reset.textContent = siteWords().reset;
	reset.addEventListener("click", () => storage.reset());
	document.getElementById("state").append(reset);
}

/**
 * What the program calls in the page (apps/ui/launcher/Page.cpp).
 * @param {SiteStorage} storage The app's.
 * @return {object} Module.site.
 */
function sitePage(storage) {
	return {
		show: (state, detail) => {
			if (state === "failed") return siteFailed(detail, storage);
			if (state === "closed") {
				if (document.body.dataset.app !== siteHome) siteOpen(storage, siteHome, false);
				return;
			}
			requestAnimationFrame(() => requestAnimationFrame(() => siteShow("open", ""))); // a frame is drawn by then
		},
		open: (app, tab) => siteOpen(storage, app, tab),
	};
}

/**
 * Starts the program once the app's files and what it kept are there.
 * @param {object} data The page's own <body>'s data.
 * @return {Promise<void>} Once the program is asked for.
 */
async function siteLoad(data) {
	const files = JSON.parse(data.files); // a file's name in the program → its name here, and its size
	const [wasm, size] = files["affrescoui_launcher.wasm"];
	const storage = new SiteStorage(data.app);
	const failed = (error) => siteFailed(String(error?.message ?? error), storage);
	const claimed = storage.claim();
	const own = siteFile(data.package);
	const arriving = fetch(wasm, { credentials: "same-origin" });
	const kept = ["--data", storage.folder];
	const page = siteElements() ? await siteView(files).catch(failed) : undefined;
	window.Module = {
		canvas: document.getElementById("canvas"),
		arguments: data.app === siteHome ? kept : [...kept, "/assets/" + data.folder], // its app.json or app.lisp
		locateFile: (name) => files[name]?.[0] ?? name,
		instantiateWasm: (imports, done) => {
			siteCompile(wasm, arriving, size, imports).then(({ instance, module }) => done(instance, module)).catch(failed);
			return {}; // it comes later
		},
		preRun: [() => {
			window.Module.addRunDependency("files");
			Promise.all([own.then(siteUnpack), storage.open(claimed)])
				.then(() => window.Module.removeRunDependency("files")).catch(failed);
		}],
		site: sitePage(storage),
		page,
		print: (text) => console.log(text),
		printErr: (text) => console.warn(text),
		onAbort: failed,
	};
	const script = document.createElement("script");
	script.src = data.program;
	script.onerror = () => failed(`${data.program} couldn't be loaded.`);
	document.body.append(script);
}

/** Opens the page's app, or says why it can't. */
function siteStart() {
	document.documentElement.lang = siteLanguage();
	if (window.top !== window.self) return siteShow("framed", ""); // no other site shows an app as a part of itself
	siteShow("loading", "");
	const draws = !siteElements(); // elements need no canvas
	if (draws && !document.createElement("canvas").getContext("webgl2")) return siteShow("unsupported", "");
	if (window.visualViewport) {
		siteFit();
		window.visualViewport.addEventListener("resize", siteFit);
		window.visualViewport.addEventListener("scroll", siteFit);
	}
	document.addEventListener("contextmenu", (event) => event.preventDefault()); // an app has menus of its own
	document.addEventListener("gesturestart", (event) => event.preventDefault()); // and zooms itself (Safari)
	siteLoad(document.body.dataset);
}

siteStart();
