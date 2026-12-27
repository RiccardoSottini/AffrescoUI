/**
 * @file
 * Joins the page of a served app to its server (apps/server/README.md): what the person does goes there over a
 * WebSocket, in order and once each, and what changed comes back. The page is there before this script and before the
 * connection: what is done until then waits, and so does what is done while the connection is broken. Typing,
 * scrolling and the focus are the browser's own: they never wait, and what the server says of them while they go on is
 * left out.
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
	if (ended) return;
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
	if (joined) write(done);
};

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
	root.dataset.live = "";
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
		waiting.forEach(write); // those sent before the break too: the server knows which it had
	});
	opening.addEventListener("message", ({data}) => {
		if (socket !== opening) return;
		tries = 0;
		clearTimeout(away);
		away = 0;
		delete root.dataset.away;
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
		away ||= setTimeout(() => { root.dataset.away = ""; }, 1500);
		const pause = Math.min(10_000, 250 * 2 ** tries++) * (0.5 + Math.random() / 2);
		retry = setTimeout(join, pause);
	});
};

/** The server ended it: the page stays as it is, and a press opens it again. */
const finish = (why) => {
	ended = why !== "busy";
	if (!ended) return; // it closes, and the page tries again later
	joined = false;
	socket.close();
	root.dataset.away = "";
	root.inert = true;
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
