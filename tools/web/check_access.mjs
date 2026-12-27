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

/** An app of this check's own: a long list, a text that echoes a field, a secret, and a count to raise. */
const checkedApp = {
	"check/json/app.json": {format: "affrescoui-app", version: 1, id: "check", name: "Check", entry: "index.screen.json"},
	"check/json/index.screen.json": {
		format: "affrescoui-screen", version: 2, window: {title: "Check"},
		fonts: {default: {file: "../../shared/fonts/Roboto-Regular.ttf", size: 14}},
		state: {name: "", word: "", count: 0, notes: "one two\nthree",
			rows: Array.from({length: 1000}, (_, at) => ({id: `r${at + 1}`, label: `Row ${at + 1}`}))},
		root: {id: "root", children: [{id: "all", type: "column", fill: true, padding: 20, gap: 10, children: [
			{id: "count", type: "label", text: "Count {{state.count}}"},
			{id: "raise", role: "button", label: "Raise", focusable: true, width: 120, height: 30, color: "#446688",
				onClick: [{set: "state.count", to: "{{state.count + 1}}"}]},
			{id: "name", type: "textarea", bind: "state.name", label: "Name", placeholder: "Yours", width: 300, height: 30, maxLength: 12},
			{id: "hello", type: "label", text: "Hello {{state.name}}!"},
			{id: "word", type: "textarea", bind: "state.word", label: "Password", secret: true, width: 300, height: 30},
			{id: "rows", type: "list", label: "Rows", items: "{{state.rows}}", width: 300, height: 400},
			{id: "notes", type: "editor", bind: "state.notes", label: "Notes", width: 300, height: 80},
		]}]},
	},
};

/** An app's files as one, as tools/web/site.py writes them for a page. */
function packed(app) {
	const files = Object.entries(app).map(([path, holds]) => [path, Buffer.from(JSON.stringify(holds))]);
	const list = Buffer.from(JSON.stringify(files.map(([path, bytes]) => [path, bytes.length]))), length = Buffer.alloc(4);
	length.writeUInt32LE(list.length);
	return Buffer.concat([length, list, ...files.map(([, bytes]) => bytes)]);
}

/** A file of the site, or of the check's own app: another app's page with its files changed. */
async function served(path) {
	if (path === "/check.pack") return packed(checkedApp);
	if (path !== "/check.html") return readFile(join(site, path === "/" ? "index.html" : path));
	const page = await readFile(join(site, "streak.html"), "utf8");
	return page.replace(/data-app="[^"]*" data-folder="[^"]*" data-package="[^"]*"/,
		'data-app="check" data-folder="check/json" data-package="check.pack"');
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

/** Habits: names, a press that opens a part, and typing in it. */
async function streak(browser) {
	const page = await open(browser, "streak");
	if (given("list")) console.log(await elements(page));
	await reads(page, "button", "Add habit");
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
	for (const part of [streak, flow, fields, phone, ...(given("cost") && name === "chromium" ? [cost] : [])]) {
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
