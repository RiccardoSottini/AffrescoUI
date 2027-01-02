/**
 * @file
 * Checks that the apps of the built site are readable and usable without being seen (ACCESSIBILITY.md, "In a browser"):
 * their elements' roles and names, a press by role, typing in the real field, and axe's rules when axe-core is
 * installed. In headless Chromium and WebKit, through Playwright (web/README.md, "Screen readers and text fields").
 *
 *   NODE_PATH=<folder>/node_modules node tools/web/check_access.mjs build-web/site [--browser=chromium] [--cost] [--list]
 *
 * --cost also measures what the elements add to the page's work, --list prints each app's elements.
 */

import {readFile} from "node:fs/promises";
import {createServer} from "node:http";
import {createRequire} from "node:module";
import {extname, join, normalize, resolve} from "node:path";

const require = createRequire(import.meta.url);
const playwright = require("playwright");
const site = resolve(process.argv[2] ?? "build-web/site");
const option = (name) => process.argv.find((argument) => argument.startsWith(`--${name}`))?.split("=")[1] ?? "";
const given = (name) => process.argv.includes(`--${name}`);

/** The types a browser needs to be told; anything else is only bytes. */
const types = {".html": "text/html", ".js": "text/javascript", ".css": "text/css", ".wasm": "application/wasm",
	".svg": "image/svg+xml", ".png": "image/png", ".json": "application/json"};

/** A value as the Lisp data that spells it: an app's files are Lisp. */
const lisp = (value) => {
	if (value === null) return "nil";
	if (Array.isArray(value)) return `[${value.map(lisp).join(" ")}]`;
	if (typeof value !== "object") return JSON.stringify(value);
	return `{${Object.entries(value).map(([key, held]) => `:${key} ${lisp(held)}`).join(" ")}}`;
};

/** An app of this check's own: a long list, a text that echoes a field, a secret, and a count to raise. */
const checkedApp = {
	"check/lisp/app.lisp": {format: "affrescoui-app", version: 1, id: "check", name: "Check", entry: "index.screen.lisp"},
	"check/lisp/index.screen.lisp": {
		format: "affrescoui-screen", version: 2, window: {title: "Check"},
		fonts: {default: {file: "../../shared/fonts/Roboto-Regular.ttf", size: 14}},
		state: {name: "", word: "", count: 0, notes: "one two\nthree",
			rows: Array.from({length: 1000}, (_, at) => ({id: `r${at + 1}`, label: `Row ${at + 1}`}))},
		root: {id: "root", children: [{id: "all", type: "column", fill: true, padding: 20, gap: 10, children: [
			{id: "count", type: "label", text: "Count {{state.count}}"},
			{id: "acts", type: "row", width: "100%", height: 30, gap: 10, children: [
				{id: "raise", role: "button", label: "Raise", focusable: true, width: 120, height: 30, color: "#446688",
					onClick: [{set: "state.count", to: "{{state.count + 1}}"}]},
				{id: "copy", role: "button", label: "Copy", focusable: true, width: 120, height: 30, color: "#446688",
					onClick: [{copy: "Counted {{state.count}}"}]}]},
			{id: "name", type: "textarea", bind: "state.name", label: "Name", placeholder: "Yours", width: 300, height: 30, maxLength: 12},
			{id: "hello", type: "label", text: "Hello {{state.name}}!"},
			{id: "word", type: "textarea", bind: "state.word", label: "Password", secret: true, width: 300, height: 30},
			{id: "rows", type: "list", label: "Rows", items: "{{state.rows}}", width: 300, height: 400},
			{id: "notes", type: "editor", bind: "state.notes", label: "Notes", width: 300, height: 80},
		]}]},
	},
};

/** An app written from right to left, in Arabic. */
const mirroredApp = {
	"mirrored/lisp/app.lisp": {format: "affrescoui-app", version: 1, id: "mirrored", name: "Mirrored", entry: "index.screen.lisp"},
	"mirrored/lisp/index.screen.lisp": {
		format: "affrescoui-screen", version: 2, window: {title: "اختبار"},
		fonts: {arabic: {file: "../../shared/fonts/NotoSansArabic-Subset.ttf", size: 14},
			default: {file: "../../shared/fonts/Roboto-Regular.ttf", size: 14, fallback: ["arabic"]}},
		state: {name: "", count: 0},
		root: {id: "root", children: [{id: "all", type: "column", dir: "rtl", fill: true, padding: 20, gap: 10, children: [
			{id: "count", type: "label", text: "{{state.count}} مرات"},
			{id: "both", type: "row", width: "100%", height: 30, gap: 10, children: [
				{id: "raise", role: "button", label: "زيادة", focusable: true, width: 120, height: 30, color: "#446688",
					onClick: [{set: "state.count", to: "{{state.count + 1}}"}]},
				{id: "lower", role: "button", label: "نقصان", focusable: true, width: 120, height: 30, color: "#886644",
					onClick: [{set: "state.count", to: "{{state.count - 1}}"}]}]},
			{id: "name", type: "textarea", bind: "state.name", label: "الاسم", width: 300, height: 30},
			{id: "hello", type: "label", text: "مرحبا {{state.name}}"},
		]}]},
	},
};

/** This check's own apps, by their pages' names. */
const ownApps = {check: checkedApp, mirrored: mirroredApp};

/** An app's files as one, as tools/web/site.py writes them for a page. */
function packed(app) {
	const files = Object.entries(app).map(([path, holds]) => [path, Buffer.from(lisp(holds))]);
	const list = Buffer.from(JSON.stringify(files.map(([path, bytes]) => [path, bytes.length]))), length = Buffer.alloc(4);
	length.writeUInt32LE(list.length);
	return Buffer.concat([length, list, ...files.map(([, bytes]) => bytes)]);
}

/** A file of the site, or of one of the check's own apps: another app's page with its files changed. */
async function served(path) {
	const [, name, type] = /^\/(\w+)\.(pack|html)$/.exec(path) ?? [];
	const app = ownApps[name];
	if (!app) return readFile(join(site, path === "/" ? "index.html" : path));
	if (type === "pack") return packed(app);
	const page = await readFile(join(site, "flow.html"), "utf8");
	return page.replace(/data-app="[^"]*" data-folder="[^"]*" data-package="[^"]*"/,
		`data-app="${name}" data-folder="${name}/lisp" data-package="${name}.pack"`);
}

/** Serves the site on this computer only. */
const server = createServer(async (request, response) => {
	const path = normalize(new URL(request.url, "http://localhost").pathname);
	try {
		const bytes = await served(path);
		response.writeHead(200, {"content-type": types[extname(path)] ?? "application/octet-stream"});
		response.end(bytes);
	} catch {
		response.writeHead(404).end();
	}
});
await new Promise((listening) => server.listen(0, "127.0.0.1", listening));
const origin = `http://127.0.0.1:${server.address().port}`;

let failed = 0;
/** Says whether something holds. */
function check(what, holds, detail = "") {
	console.log(`  ${holds ? "ok  " : "FAIL"} ${what}${holds || !detail ? "" : `: ${detail}`}`);
	if (!holds) ++failed;
}

/** Waits until something holds on the page, or says that it doesn't. */
async function until(what, holds, timeout = 10000) {
	const end = Date.now() + timeout;
	let last = "";
	while (Date.now() < end) {
		try {
			if (await holds()) return check(what, true);
		} catch (error) {
			last = String(error).split("\n")[0];
		}
		await new Promise((later) => setTimeout(later, 100));
	}
	check(what, false, last || "it didn't happen in time");
}

/** Opens an app, and waits for its elements; without them when `layer` is false. */
async function open(browser, app, options = {}, layer = true) {
	const page = await browser.newPage({viewport: {width: 1200, height: 800}, locale: "en-US", ...options});
	console.log(` ${app}${options.isMobile ? " on a phone" : ""}`);
	if (!layer) await page.addInitScript(() => {
		let module_;
		Object.defineProperty(window, "Module", {get: () => module_, set: (made) => { module_ = Object.assign(made, {accessibility: false}); }});
	});
	return enter(page, app, layer);
}

/** Goes to an app on a page, and waits for its elements. */
async function enter(page, app, layer = true) {
	page.on("pageerror", (error) => check("no error on the page", false, String(error)));
	await page.goto(`${origin}/${app}.html`);
	await page.waitForSelector('#state[data-state="open"]', {state: "attached", timeout: 60000});
	if (layer) await page.waitForFunction(() => document.querySelectorAll("#canvas ~ div [aria-label]").length > 3, undefined, {timeout: 30000});
	return page;
}

/** Every element of the app: its role, its name, its place and what it holds. */
const elements = (page) => page.evaluate(() => [...document.querySelectorAll("#canvas ~ div *")].map((element) => ({
	role: element.getAttribute("role") ?? element.localName, name: element.getAttribute("aria-label") ?? element.textContent.slice(0, 60),
	value: element.value ?? "", box: Object.values(element.getBoundingClientRect().toJSON()).slice(0, 4).map(Math.round)})));

/** Checks the page against axe's rules, if axe-core is installed. */
async function audit(page) {
	let axe = "";
	try {
		axe = require.resolve("axe-core/axe.min.js");
	} catch {
		console.log("  --   axe-core isn't installed: its rules aren't checked");
		return;
	}
	await page.evaluate(await readFile(axe, "utf8")); // past the page's policy, which lets no other script in
	const found = await page.evaluate(async () => (await window.axe.run(document, {resultTypes: ["violations"]})).violations
		.map((rule) => `${rule.id} (${rule.impact}) on ${rule.nodes.length}: ${rule.nodes[0].html.slice(0, 160)}`));
	check("axe finds nothing", found.length === 0, found.join("\n       "));
}

/** What an app shows is there to be read: an element with a role and a name. */
async function reads(page, role, name) {
	await until(`reads the ${role} "${name}"`, async () => await page.getByRole(role, {name, exact: true}).count() > 0);
}

/** Presses an element as a screen reader does: with no pointer. */
const press = (page, role, name) => page.getByRole(role, {name, exact: true}).first().dispatchEvent("click");

/** Clicks where an element is drawn, as a mouse does: on the canvas. */
async function clickAt(page, role, name) {
	const {x, y, width, height} = await page.getByRole(role, {name, exact: true}).first().boundingBox();
	await page.mouse.click(x + width / 2, y + height / 2);
}

/** The field with the page's focus. */
const typedIn = (page) => page.evaluate(() => {
	const {localName, type, value, selectionStart, selectionEnd} = document.activeElement;
	return {tag: localName, type, value, from: selectionStart, to: selectionEnd,
		name: document.activeElement.getAttribute("aria-label")};
});

/** Habits: names of controls that show only an icon, and what its controls hold. */
async function streak(browser) {
	const page = await open(browser, "streak");
	if (given("list")) console.log(await elements(page));
	await reads(page, "button", "Add habit");
	await audit(page);
	await page.close();
}

/** A form: Tab goes through it as on a desktop, from its first field. */
async function signIn(browser) {
	const page = await open(browser, "sign-in");
	if (given("list")) console.log(await elements(page));
	await reads(page, "textbox", "Email");
	for (const name of ["Email", "Continue", "Sign in with a passkey"]) {
		await page.keyboard.press("Tab");
		await until(`Tab goes to "${name}"`, () => page.evaluate((said) =>
			(document.activeElement.getAttribute("aria-label") ?? document.activeElement.textContent) === said, name));
	}
	await audit(page);
	await page.close();
}

/** Another app: its page has elements, no error, and nothing that axe finds. */
async function arcadia(browser) {
	const page = await open(browser, "arcadia");
	if (given("list")) console.log(await elements(page));
	check("every control has a name", (await elements(page)).every(({role, name}) => role !== "button" || name !== ""));
	await audit(page);
	await page.close();
}

/** A board: its cards, and a new one written in its composer. */
async function flow(browser) {
	const page = await open(browser, "flow");
	if (given("list")) console.log(await elements(page));
	await reads(page, "tab", "All issues");
	await reads(page, "button", "Upgrade the build toolchain, chore, Jon Doe, Backlog");
	await reads(page, "link", "Roadmap");
	await reads(page, "link", "Inbox 3");
	await audit(page);
	await press(page, "button", "New issue in Backlog");
	await until("pressing a button by role opens the field it opens", async () => ["input", "textarea"].includes((await typedIn(page)).tag));
	await page.keyboard.type("Read it aloud");
	await page.keyboard.press("Enter");
	await until("and what is typed there becomes a card", () => page.getByRole("button", {name: /^Read it aloud/}).count());
	await page.close();
}

/** The check's own app: everything a field does, the focus, and a long list. */
async function fields(browser, name) {
	const page = await open(browser, "check");
	if (given("list")) console.log(await elements(page));
	await press(page, "button", "Raise");
	await until("a press by role does what a click does", () => page.getByText("Count 1", {exact: true}).count());
	await clickAt(page, "textbox", "Name");
	await until("a click on the canvas gives the field the page's focus", async () => (await typedIn(page)).name === "Name");
	await page.keyboard.type("Ada L");
	await until("what is typed reaches the app", () => page.getByText("Hello Ada L!", {exact: true}).count());
	await page.keyboard.press("Backspace");
	await page.keyboard.press("Backspace");
	await until("so does what is deleted", () => page.getByText("Hello Ada!", {exact: true}).count());
	await page.evaluate(() => {
		const data = new DataTransfer();
		data.setData("text/plain", " of the engines");
		document.activeElement.dispatchEvent(new ClipboardEvent("paste", {clipboardData: data, bubbles: true, cancelable: true}));
	});
	await until("a paste is cut where the field says", () => page.getByText("Hello Ada of the e!", {exact: true}).count());
	await until("and the page's field holds the same", async () => (await typedIn(page)).value === "Ada of the e");
	await page.keyboard.press(process.platform === "darwin" ? "Meta+a" : "Control+a");
	await until("selecting all selects it on the page", async () => (await typedIn(page)).from === 0);
	if (name === "chromium") {
		const devtools = await page.context().newCDPSession(page);
		await devtools.send("Input.imeSetComposition", {text: "に", selectionStart: 1, selectionEnd: 1});
		await devtools.send("Input.imeSetComposition", {text: "にほ", selectionStart: 2, selectionEnd: 2});
		await devtools.send("Input.insertText", {text: "日本"});
		await until("a composition ends as what was chosen", () => page.getByText("Hello 日本!", {exact: true}).count());
	}
	await page.keyboard.press("Tab");
	await until("Tab goes to the next field", async () => (await typedIn(page)).name === "Password");
	await page.keyboard.type("hunter2");
	await until("a secret is dots on the page", async () => (await typedIn(page)).value === "•".repeat(7));
	check("and a password field", (await typedIn(page)).type === "password");
	check("its text is nowhere on the page", !(await page.content()).includes("hunter2"));
	await clickAt(page, "textbox", "Notes");
	await until("an editor is a field of several lines", async () => (await typedIn(page)).value === "one two\nthree");
	await page.keyboard.press("ArrowUp");
	await page.keyboard.press("Home");
	await until("the arrows move the page's caret with the app's", async () => (await typedIn(page)).to === 0);
	await page.keyboard.press("Shift+ArrowRight");
	await until("and select with it", async () => (await typedIn(page)).to === 1);
	await page.keyboard.type("O");
	await until("what is typed takes the place of what is selected", async () => (await typedIn(page)).value === "One two\nthree");
	await page.keyboard.press("Enter");
	await until("Enter breaks the line", async () => (await typedIn(page)).value === "O\nne two\nthree");
	await page.keyboard.press("Backspace");
	await until("and Backspace joins it", async () => (await typedIn(page)).value === "One two\nthree");
	await page.evaluate(() => document.activeElement.setSelectionRange(4, 7));
	await page.keyboard.type("2");
	await until("what the page selects is what is edited", async () => (await typedIn(page)).value === "One 2\nthree");
	await page.keyboard.press(`${process.platform === "darwin" ? "Meta" : "Control"}+z`);
	await until("undo is the app's", async () => (await typedIn(page)).value === "One two\nthree");
	await reads(page, "option", "Row 1");
	const row = page.getByRole("option", {name: "Row 1", exact: true});
	check("a row says its place", await row.getAttribute("aria-setsize") === "1000" && await row.getAttribute("aria-posinset") === "1");
	const drawn = await page.getByRole("option").count();
	check("only the rows in view are elements", drawn > 10 && drawn < 60, `${drawn}`);
	const box = await page.getByRole("listbox", {name: "Rows"}).boundingBox();
	await page.mouse.move(box.x + 50, box.y + 100);
	await page.mouse.wheel(0, 6000);
	await until("scrolled, the list has the rows now in view", async () => await row.count() === 0 && await page.getByRole("option").count() > 10);
	await press(page, "option", (await page.getByRole("option").nth(10).getAttribute("aria-label"))
		?? await page.getByRole("option").nth(10).textContent());
	await until("a row is selected by role", () => page.locator('[role="option"][aria-selected="true"]').count());
	await audit(page);
	await page.close();
}

/** A phone: the keyboard's field within the touch, and the browser's own button that hides the keyboard. */
async function phone(browser) {
	const page = await open(browser, "check", {viewport: {width: 390, height: 780}, hasTouch: true, isMobile: true, deviceScaleFactor: 2});
	const {x, y, width, height} = await page.getByRole("textbox", {name: "Name"}).boundingBox();
	await page.touchscreen.tap(x + width / 2, y + height / 2);
	await until("a tap gives the field the page's focus", async () => (await typedIn(page)).name === "Name");
	await page.keyboard.type("Ada");
	await until("what is typed reaches the app", () => page.getByText("Hello Ada!", {exact: true}).count());
	await page.evaluate(() => document.activeElement.blur());
	await new Promise((later) => setTimeout(later, 500));
	check("once hidden, the keyboard stays so", (await typedIn(page)).tag === "body");
	await page.touchscreen.tap(x + width / 2, y + height / 2);
	await until("and comes back with another tap", async () => (await typedIn(page)).name === "Name");
	await page.close();
}

/** From right to left: the elements are where the app is drawn, and its text is typed and read as written. */
async function mirrored(browser) {
	const page = await open(browser, "mirrored", {locale: "ar"});
	if (given("list")) console.log(await elements(page));
	await page.evaluate(() => { document.documentElement.dir = "rtl"; }); // a page that is mirrored itself moves nothing
	const [first, second] = [await page.getByRole("button", {name: "زيادة"}).boundingBox(), await page.getByRole("button", {name: "نقصان"}).boundingBox()];
	check("the first button is the one on the right", first.x > second.x && first.x + first.width > 1100, JSON.stringify([first, second]));
	await clickAt(page, "button", "زيادة");
	await until("a click where an element is reaches what is drawn there", () => page.getByText("1 مرات", {exact: true}).count());
	await clickAt(page, "textbox", "الاسم");
	await until("the field gets the page's focus", async () => (await typedIn(page)).name === "الاسم");
	await page.keyboard.type("سلمى");
	await until("what is typed reaches the app", () => page.getByText("مرحبا سلمى", {exact: true}).count());
	check("and the field runs as the app's", await page.evaluate(() => getComputedStyle(document.activeElement).direction) === "rtl");
	await page.keyboard.press("Backspace");
	await until("so does what is deleted", () => page.getByText("مرحبا سلم", {exact: true}).count());
	await audit(page);
	await page.close();
}

/** At 200% zoom: a window half as wide and high, drawn twice as fine, is what the browser makes of it. */
async function zoomed(browser) {
	const page = await open(browser, "check", {viewport: {width: 600, height: 400}, deviceScaleFactor: 2});
	const shown = await page.evaluate(() => {
		const canvas = document.querySelector("#canvas"), box = canvas.getBoundingClientRect();
		return [box.width, box.height, canvas.width / box.width];
	});
	check("the app fills the window, and is drawn as fine", JSON.stringify(shown) === "[600,400,2]", JSON.stringify(shown));
	await clickAt(page, "button", "Raise");
	await until("a click where an element is reaches what is drawn there", () => page.getByText("Count 1", {exact: true}).count());
	await clickAt(page, "textbox", "Name");
	await page.keyboard.type("Ada");
	await until("what is typed reaches the app", () => page.getByText("Hello Ada!", {exact: true}).count());
	await audit(page);
	await page.setViewportSize({width: 1200, height: 800}); // and back at 100%
	await until("the elements follow the window", async () => (await page.getByRole("main").boundingBox()).width === 1200);
	await clickAt(page, "button", "Raise");
	await until("and are still where the app is drawn", () => page.getByText("Count 2", {exact: true}).count());
	await page.close();
}

/** A password: in no element, attribute, field, log or clipboard. The person's own clipboard is never written. */
async function secret(browser) {
	const page = await browser.newPage({viewport: {width: 1200, height: 800}, locale: "en-US"});
	const said = [];
	page.on("console", (message) => said.push(message.text()));
	await page.addInitScript(() => {
		window.copied = [];
		const clipboard = {writeText: async (text) => { window.copied.push(text); }, readText: async () => "",
			write: async (items) => { window.copied.push(JSON.stringify(items)); }};
		Object.defineProperty(navigator, "clipboard", {get: () => clipboard});
		window.addEventListener("keydown", (event) => { // the app copies by itself: the browser's own way never runs
			if ((event.metaKey || event.ctrlKey) && ["c", "x"].includes(event.key)) event.preventDefault();
		}, true);
	});
	await enter(page, "check");
	const chord = process.platform === "darwin" ? "Meta" : "Control";
	const copies = async (field, text) => {
		await clickAt(page, "textbox", field);
		await until(`${field} has the focus`, async () => (await typedIn(page)).name === field);
		await page.keyboard.type(text);
		await until("and what was typed", async () => (await typedIn(page)).value.length === text.length);
		for (const key of ["a", "c"]) await page.keyboard.press(`${chord}+${key}`);
		await new Promise((later) => setTimeout(later, 500));
	};
	await copies("Name", "Ada");
	check("an ordinary text is copied, before the mouse moves again", (await page.evaluate(() => window.copied)).includes("Ada"));
	await press(page, "button", "Copy");
	await until("so is what a button pressed by role copies", () => page.evaluate(() => window.copied.includes("Counted 0")));
	await copies("Password", "hunter2");
	const held = () => page.evaluate(() => [...document.querySelectorAll("*")].flatMap((element) =>
		[element.value, element.defaultValue, ...[...element.attributes].map(({value}) => value), ...(element.children.length ? [] : [element.textContent])])
		.filter((text) => typeof text === "string" && /hunter|unter2/.test(text)));
	check("a password is in no element, attribute or field", (await held()).length === 0, (await held()).join(", "));
	await page.keyboard.press(`${chord}+x`);
	await new Promise((later) => setTimeout(later, 500));
	const copied = await page.evaluate(() => window.copied);
	check("copying or cutting it gives nothing of it", !copied.some((text) => /hunter|unter2/.test(text)), JSON.stringify(copied));
	check("nor is it in what the page logs", !said.some((text) => text.includes("hunter2")));
	check("nor in the page's storage or address", !await page.evaluate(() =>
		(JSON.stringify({...localStorage}) + JSON.stringify({...sessionStorage}) + location.href).includes("hunter2")));
	await page.close();
}

/** What the elements add to the page's work, in milliseconds of the main thread for each frame that changes. */
async function cost(browser) {
	const measured = {};
	let raise = null, rows = null; // where they are drawn, which only the page with elements tells
	for (const layer of [true, false]) {
		const page = await open(browser, "check", {}, layer);
		const devtools = await page.context().newCDPSession(page);
		await devtools.send("Performance.enable");
		const spent = async () => Object.fromEntries((await devtools.send("Performance.getMetrics")).metrics.map(({name, value}) => [name, value])).TaskDuration;
		const frame = () => page.evaluate(() => new Promise((drawn) => requestAnimationFrame(() => requestAnimationFrame(drawn))));
		const timed = async (times, act) => {
			const before = await spent();
			for (let i = 0; i < times; ++i) await act(i);
			return (await spent() - before) / times * 1000;
		};
		raise ??= await page.getByRole("button", {name: "Raise"}).boundingBox();
		rows ??= await page.getByRole("listbox", {name: "Rows"}).boundingBox();
		const idle = await timed(100, frame);
		await page.mouse.move(raise.x + 20, raise.y + 10);
		const one = await timed(200, async () => { await page.mouse.down(); await page.mouse.up(); await frame(); });
		if (layer) await until("the count was raised", () => page.getByText("Count 200", {exact: true}).count());
		await page.mouse.move(rows.x + 20, rows.y + 100);
		const scroll = await timed(200, async (i) => { await page.mouse.wheel(0, i < 100 ? 240 : -240); await frame(); });
		if (layer) await until("the list came back to its first row", () => page.getByRole("option", {name: "Row 1", exact: true}).count());
		measured[layer ? "with" : "without"] = {idle, "one text changed": one, "rows scrolled": scroll};
		await page.close();
	}
	console.log("  main thread per frame, in ms:");
	console.table(measured);
}

const arguments_ = {chromium: ["--use-angle=metal", "--enable-gpu", "--ignore-gpu-blocklist"], webkit: []};
for (const name of option("browser") ? [option("browser")] : ["chromium", "webkit"]) {
	console.log(name);
	const browser = await playwright[name].launch({args: process.platform === "darwin" ? arguments_[name] : []});
	for (const part of [streak, flow, signIn, arcadia, fields, phone, mirrored, zoomed, secret, ...(given("cost") && name === "chromium" ? [cost] : [])]) {
		try {
			await part(browser, name);
		} catch (error) {
			check(`${part.name} runs to its end`, false, String(error).split("\n")[0]);
		}
	}
	await browser.close();
}
server.close();
console.log(failed === 0 ? "Everything holds." : `${failed} failed.`);
process.exit(failed === 0 ? 0 : 1);
