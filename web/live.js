/**
 * @file
 * Joins the page of a served app to its server (apps/server/README.md): what the person does goes there over a
 * WebSocket, in order and once each, and what changed comes back. The page is there before this script and before the
 * connection: what is done until then waits, and so does what is done while the connection is broken. Typing,
 * scrolling and the focus are the browser's own: they never wait, and what the server says of them while they go on is
 * left out.
 *
 * Where the server gives out the engine, it loads behind the page once the page is quiet, opens the same session, and
 * takes the page over: what the person was in the middle of goes to it, and nothing they do meanwhile is lost.
 */

import {createView} from "./view.js";

const root = document.querySelector(".affresco-view");
const told = JSON.parse(document.querySelector('meta[name="affresco"]').content);
const pictures = new Map(Object.entries(told.pictures));
const darkColours = matchMedia("(prefers-color-scheme: dark)");

/** The most things done that wait for the server: past them, the pointer's moves and then the oldest are let go. */
const waitingMost = 1000;
/** Kinds of which only the last counts, when several wait for the same element. */
const lastCounts = new Set(["move", "scroll", "text", "slide"]);

let session = told.session, socket = null, joined = false, ended = false;
let got = 0; // the last message applied
let count = 0; // the last thing done
let early = 0; // the last thing done before the first message came
let waiting = []; // {n, input, sent}: done, and not yet handled by the server
let tries = 0, retry = 0, away = 0;
let engine = null; // the engine behind the page, from loadEngine() on

/* What the page is seen on */

const display = () => ({
	width: root.clientWidth,
	height: root.clientHeight,
	scale: devicePixelRatio,
	dark: darkColours.matches,
	touch: matchMedia("(pointer: coarse)").matches,
	contrast: matchMedia("(prefers-reduced-transparency: reduce)").matches,
});
let displayed = "", showing = 0;
const showDisplay = () => {
	clearTimeout(showing);
	showing = setTimeout(() => {
		const now = JSON.stringify(display());
		if (!joined || now === displayed) return;
		displayed = now;
		socket.send("d" + now);
	}, 100);
};

/* What the person does */

const write = (done) => {
	done.sent = true;
	socket.send("i" + done.n + " " + JSON.stringify(done.input));
};
const onInput = (input) => {
	if (ended || engine?.shown) return;
	if (input.kind === "resize") return showDisplay();
	const last = waiting.at(-1);
	if (last && !last.sent && lastCounts.has(input.kind) && last.input.kind === input.kind && last.input.id === input.id) {
		last.input = input;
		return;
	}
	if (waiting.length >= waitingMost) {
		waiting = waiting.filter((done) => done.input.kind !== "move" || done.sent);
		if (waiting.length >= waitingMost) waiting.shift();
	}
	const done = {n: ++count, input, sent: false};
	waiting.push(done);
	if (!got) early = count;
	lastDone = performance.now();
	if (joined && !engine?.asked) write(done); // asked to hand over: kept until it is known who this is for
};

let lastDone = 0; // when the person last did something

/** Whether the server says something the person has changed since: it doesn't know yet. */
const isOld = ([kind, id, name]) => {
	const since = (...kinds) => waiting.some((done) => kinds.includes(done.input.kind) && (id === undefined || done.input.id === id));
	if (kind === "focus") return waiting.some((done) => ["focus", "press", "activate", "text"].includes(done.input.kind));
	if (kind !== "attribute") return false;
	if (name === "value") return since("text", "slide");
	if (name === "checked") return since("check");
	return (name === "data-scroll-left" || name === "data-scroll-top") && since("scroll");
};

/* The elements */

const picture = (id) => {
	const address = pictures.get(id);
	if (!address) return null;
	const image = new Image();
	image.src = address;
	return image.decode().then(() => image, () => null);
};
const view = createView(root, {onInput, picture, adopt: true});
if (darkColours.matches) { // the elements took over the light colours: the dark ones were in the page's sheet alone
	for (const {cssRules, conditionText} of [...document.styleSheets].flatMap((sheet) => [...sheet.cssRules])) {
		if (!conditionText?.includes("prefers-color-scheme")) continue;
		for (const {selectorText, style} of cssRules)
			for (const element of root.querySelectorAll(selectorText))
				for (const name of style) element.style.setProperty(name, style.getPropertyValue(name));
	}
}

/** Loads the fonts a message tells of. */
const addFonts = (fonts) => {
	for (const {name, usual, whole, unusual} of fonts) {
		if ([...document.fonts].some((face) => face.family.replaceAll('"', "") === name)) continue; // the page's sheet has it
		if (usual) document.fonts.add(new FontFace(name, `url(${usual})`, {display: "swap"}));
		if (whole) document.fonts.add(new FontFace(name, `url(${whole})`, {display: "swap", unicodeRange: unusual}));
	}
};

/** Shows something over the page. */
const notice = (...parts) => {
	document.querySelector(".affresco-notice")?.remove();
	const box = document.createElement("div");
	box.className = "affresco-notice";
	box.setAttribute("role", "status");
	box.append(...parts);
	document.body.append(box);
	return box;
};

/** Opens a web address the person agreed to open; where the browser stops that, shows it to press. */
const openAddress = (address) => {
	if (!/^https?:\/\//.test(address)) return;
	const opened = window.open(address, "_blank");
	if (opened) {
		opened.opener = null;
		return;
	}
	const link = Object.assign(document.createElement("a"), {href: address, target: "_blank", rel: "noopener noreferrer", textContent: address});
	const box = notice(link);
	link.addEventListener("click", () => box.remove());
};

/* The connection */

const apply = (message) => {
	if (message.end) return finish(message.end);
	if (message.number <= got) return; // sent again, and it had come
	if (message.session && message.session !== session) {
		if (engine?.shown) return location.reload(); // the engine's home is gone: it begins again
		// The server doesn't know what this page was: what was done in it means nothing in the new one
		if (message.tree && got) waiting = [];
		session = message.session;
	}
	waiting = waiting.filter((done) => done.n > message.done);
	for (const [id, address] of Object.entries(message.pictures ?? {})) pictures.set(id, address);
	if (message.fonts) addFonts(message.fonts);
	if (message.tree) {
		view.replace(message.tree);
		if (message.focus) view.apply([["focus", message.focus]]);
	}
	if (message.patches) view.apply(message.patches.filter((patch) => !isOld(patch)));
	got = message.number;
	if (message.open) openAddress(message.open);
	socket.send("g" + got);
	if ("taken" in message) handed(message.taken);
	root.dataset.live = "";
	loadEngine();
};

const join = () => {
	clearTimeout(retry);
	const opening = new WebSocket(new URL("/live", location.href.replace(/^http/, "ws")));
	socket = opening;
	opening.addEventListener("open", () => {
		const seen = display();
		displayed = JSON.stringify(seen);
		opening.send("h" + JSON.stringify({session, language: document.documentElement.lang, got, early, ...seen}));
		joined = true;
		if (engine && !engine.shown) engine.asked = false; // the server may not have heard it
		waiting.forEach(write); // those sent before the break too: the server knows which it had
		joinEngine();
	});
	opening.addEventListener("message", ({data}) => {
		if (socket !== opening) return;
		tries = 0;
		clearTimeout(away);
		away = 0;
		delete root.dataset.away;
		if (data[0] === "e") return hearEngine(data);
		try {
			apply(JSON.parse(data));
		} catch (error) {
			console.warn("The page is asked for again:", error);
			opening.send("l");
		}
	});
	opening.addEventListener("close", () => {
		if (socket !== opening || ended) return;
		joined = false;
		leaveEngine();
		away ||= setTimeout(() => { root.dataset.away = ""; }, 1500);
		const pause = Math.min(10_000, 250 * 2 ** tries++) * (0.5 + Math.random() / 2);
		retry = setTimeout(join, pause);
	});
};

/* The engine */

/** How long the person must have done nothing before the engine takes the page over, in milliseconds. */
const quietTime = 600;
/** The same while they are in a text field: a pause between two words isn't enough. */
const typingTime = 4000;
/** How often the server is asked to hand the page over before the page stays as it is. */
const mostAsked = 5;
/** Set, in this tab, when the engine failed after it had taken a page over. */
const engineFailed = "affresco.engine.failed";

/** Whether this browser should have the engine: it can draw, and its connection and memory are worth it. */
const engineWorks = () => {
	try {
		if (sessionStorage.getItem(engineFailed)) return false;
	} catch {
		// a browser that keeps nothing: it is tried again
	}
	const {saveData, effectiveType = ""} = navigator.connection ?? {};
	if (saveData || effectiveType.includes("2g") || navigator.deviceMemory < 2) return false;
	const probe = document.createElement("canvas").getContext("webgl2");
	probe?.getExtension("WEBGL_lose_context")?.loseContext();
	return probe !== null;
};

/** What a person does with the page: until the engine shows the app, it is the page's alone. */
const theirs = /^(key|mouse|pointer(?!lock)|touch|wheel|click|contextmenu|cut|copy|paste)/;
/** Keeps from the engine what is done in the page while it waits behind it: it listens to the whole page, and would take keys. */
const keepFrom = (target) => {
	const add = target.addEventListener, remove = target.removeEventListener, kept = new WeakMap();
	target.addEventListener = (type, listener, options) => {
		if (!listener || !theirs.test(type) || options?.signal) return add.call(target, type, listener, options); // a signal: the view's
		if (!kept.has(listener)) kept.set(listener, (event) => {
			if (engine.shown) return listener.handleEvent ? listener.handleEvent(event) : listener.call(target, event);
		});
		add.call(target, type, kept.get(listener), options);
	};
	target.removeEventListener = (type, listener, options) => remove.call(target, type, kept.get(listener) ?? listener, options);
};

/** Loads the engine behind the page, once, when the page has nothing else to do. */
const loadEngine = () => {
	if (engine || !told.engine || !engineWorks()) return;
	const box = Object.assign(document.createElement("div"), {id: "canvas-container", inert: true});
	const canvas = Object.assign(document.createElement("canvas"), {id: "canvas", tabIndex: 0});
	box.append(canvas);
	document.body.append(box);
	engine = {box, canvas, tell: null, open: false, queue: [], ready: false, asked: false, handed: false, times: 0, shown: false, watch: 0};
	const start = () => {
		[window, document].forEach(keepFrom);
		window.Module = {
			canvas,
			locateFile: (name) => told.engine[name] ?? name,
			noInitialRun: true,
			onRuntimeInitialized: () => window.Module.callMain(["--mirror"]),
			mirrorPage: { // what web/device.js gives it on a phone
				address: "",
				ticket: () => "page", // the connection is the page's own: nothing else opens it
				keep: () => {},
				show: showEngine,
				notice: (text) => { if (engine.shown) passing(text); },
				part: () => {},
				title: () => {},
				restart: () => location.reload(),
				reachable: async () => false,
				channel: engineChannel,
			},
			onAbort: () => showEngine("failed"),
		};
		const script = document.createElement("script");
		script.src = told.engine["affrescoui_launcher.js"];
		script.addEventListener("error", () => dropEngine());
		document.body.append(script);
	};
	if (told.eager) start();
	else if (window.requestIdleCallback) requestIdleCallback(start, {timeout: 5000});
	else setTimeout(start, 1500);
};

/** The engine's connection to its home, over the page's own. Returns what sends a message, or with null ends it. */
const engineChannel = (tell) => {
	engine.tell = tell;
	engine.open = false;
	engine.queue = [];
	joinEngine();
	return (text) => {
		if (engine.tell !== tell) return;
		if (text === null) {
			if (engine.open) socket.send("e-");
			engine.tell = null;
		} else if (engine.open) socket.send("e:" + text);
		else engine.queue.push(text);
	};
};
const joinEngine = () => {
	if (!engine?.tell || engine.open || !joined) return;
	engine.open = true;
	socket.send("e+");
	for (const text of engine.queue.splice(0)) socket.send("e:" + text);
};
/** The connection broke, or the home let go: the engine asks for another. */
const leaveEngine = () => {
	if (!engine?.open) return;
	const {tell} = engine;
	engine.tell = null;
	engine.open = false;
	tell?.(null);
};
const hearEngine = (data) => {
	if (data === "e-") leaveEngine();
	else if (engine?.open) {
		// Behind what the engine hasn't confirmed yet, what it is handed may come after the server's answer
		if (engine.asked && data.includes('"type":"continue"')) engine.handed = true;
		engine.tell?.(data.slice(2));
	}
};

/** The engine tells how it is: once it shows the app, it takes the page over at the first quiet moment. */
const showEngine = (state) => {
	if (state === "failed") return dropEngine();
	if (state !== "open" || engine.ready) return;
	engine.ready = true;
	engine.watch = setInterval(askEngine, 200);
};

/** Whether the page can change hands now: nothing under way, and nothing in it that the server doesn't have. */
const isQuiet = () => {
	if (!joined || waiting.length || document.hidden) return false;
	// A password never leaves the field but to its own app: it isn't handed over, so it isn't interrupted
	if ([...root.querySelectorAll("input[type=password]")].some((field) => field.value)) return false;
	const field = document.activeElement;
	const typing = field?.matches("input, textarea") && root.contains(field);
	if (typing && matchMedia("(pointer: coarse)").matches) return false; // the keyboard would close
	// The engine's fields of one line have their caret at the end: it isn't taken from where the person put it
	if (typing && field.matches("input[type=text]") && field.selectionStart !== field.value.length) return false;
	return performance.now() - lastDone > (typing ? typingTime : quietTime);
};
const askEngine = () => {
	if (engine.asked || !engine.open || !isQuiet()) return;
	if (++engine.times > mostAsked) return dropEngine();
	engine.asked = true;
	engine.handed = false;
	socket.send("s");
};

/** The server answered: the engine has what the person was in the middle of, or not now. */
const handed = async (taken) => {
	if (!engine?.asked || engine.shown) return;
	const frame = () => new Promise(requestAnimationFrame);
	const latest = performance.now() + 3000;
	while (taken && !engine.handed && engine.open && performance.now() < latest) await frame();
	if (taken) { // two frames: it draws what it was handed
		await new Promise((done) => setTimeout(done, 0));
		for (let i = 0; i < 2; ++i) await frame();
	}
	if (!taken || !engine.handed || waiting.length || !engine.open) { // the person went on here meanwhile, and so does the page
		if (taken && joined) socket.send("b");
		engine.asked = false;
		if (joined) waiting.filter((done) => !done.sent).forEach(write);
		return;
	}
	clearInterval(engine.watch);
	engine.shown = true;
	const {value, selectionStart: from, selectionEnd: to, selectionDirection: way} = document.activeElement;
	const inField = document.activeElement.localName === "textarea" && root.contains(document.activeElement);
	if (root.contains(document.activeElement)) document.activeElement.blur();
	root.hidden = true;
	engine.box.inert = false;
	engine.box.dataset.shown = "";
	engine.canvas.focus({preventScroll: true});
	// The server knows a field's text and not its caret: the browser's own is put in the engine's field once it is there
	for (let i = 0, stays = 0; inField && i < 30 && stays < 3; ++i) {
		await frame();
		const field = document.activeElement;
		if (field === engine.canvas) continue;
		if (field.value !== value) return; // the person went on
		if (field.selectionStart === from && field.selectionEnd === to) {
			++stays;
			continue;
		}
		field.setSelectionRange(from, to, way);
		document.dispatchEvent(new Event("selectionchange")); // at once: at its next frame the engine puts back its own
	}
};

/** The engine can't show the app: the page goes on as it was, or begins again without it. */
const dropEngine = () => {
	clearInterval(engine.watch);
	if (engine.shown) {
		try {
			sessionStorage.setItem(engineFailed, "1");
			location.reload();
		} catch {
			// it would fail again and again: what shows stays
		}
		return;
	}
	const kept = waiting.filter((done) => !done.sent);
	if (engine.open && joined) socket.send("e-");
	if (engine.asked && joined) socket.send("b");
	engine.tell = null;
	engine.open = engine.asked = engine.ready = false;
	engine.box.remove();
	if (joined) kept.forEach(write);
};

/** Says something for a few seconds. */
const passing = (text) => {
	const box = notice(text);
	setTimeout(() => box.remove(), 7000);
};

/** The server ended it: the page stays as it is, and a press opens it again. */
const finish = (why) => {
	ended = why !== "busy";
	if (!ended) return; // it closes, and the page tries again later
	joined = false;
	socket.close();
	root.dataset.away = "";
	root.inert = true;
	if (engine) engine.box.inert = true;
	const again = Object.assign(document.createElement("button"), {type: "button", textContent: "↻"});
	again.setAttribute("aria-label", "Reload");
	again.addEventListener("click", () => location.reload());
	notice(document.title, again).dataset.why = why;
	again.focus();
};

addEventListener("online", () => { if (!joined && !ended) join(); });
document.addEventListener("visibilitychange", () => { if (!document.hidden && !joined && !ended && socket.readyState > 1) join(); });
darkColours.addEventListener("change", showDisplay);
addEventListener("resize", showDisplay); // the scale may change and not the size
join();
