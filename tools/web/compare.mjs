/**
 * @file
 * Compares how each app of the built site looks in a browser with how it looks on the desktop, at one size and one scale:
 * the desktop's first frame (affrescoui render) and the page in headless Chromium and WebKit, through Playwright
 * (web/README.md, "Checking").
 *
 *   NODE_PATH=<folder>/node_modules node tools/web/compare.mjs [build-web/site] [--cli=build/affrescoui]
 *       [--out=build-web/compare] [--size=1280x800] [--scale=1] [--scheme=light|dark] [--browser=chromium]
 *       [--only=flow,index] [--notation=lisp] [--open]
 *
 * A pixel counts as different once a channel is off by more than `levelTolerance`; a page passes with at most
 * `shareTolerance` of its pixels different, or with what `expected` says. The three pictures of each app and what differs
 * are written to --out. With --open it needs no desktop build: a page passes if its app opens and draws.
 */

import {execFileSync, spawn} from "node:child_process";
import {mkdirSync, readFileSync, readdirSync, writeFileSync} from "node:fs";
import {createRequire} from "node:module";
import {dirname, join, resolve} from "node:path";
import {createInterface} from "node:readline";
import {fileURLToPath} from "node:url";

const require = createRequire(import.meta.url);
const playwright = require("playwright");
const root = resolve(dirname(fileURLToPath(import.meta.url)), "../..");
const option = (name, otherwise) =>
	process.argv.find((argument) => argument.startsWith(`--${name}=`))?.slice(name.length + 3) ?? otherwise;
const site = resolve(process.argv.slice(2).find((argument) => !argument.startsWith("--")) ?? join(root, "build-web/site"));
const cli = resolve(option("cli", join(root, "build/affrescoui")));
const out = resolve(option("out", join(root, "build-web/compare")));
const [width, height] = option("size", "1280x800").split("x").map(Number);
const scale = Number(option("scale", "1"));

/**
 * This computer's look, light or dark, which the desktop's pictures follow and the pages are given too.
 * @return {string} "light" or "dark".
 */
function look() {
	if (process.platform !== "darwin") return "light";
	try {
		return execFileSync("defaults", ["read", "-g", "AppleInterfaceStyle"], {encoding: "utf8", stdio: ["ignore", "pipe", "ignore"]}).trim().toLowerCase();
	} catch {
		return "light"; // it is only set when dark
	}
}
const scheme = option("scheme", look());

/** How far a channel may be off, of 255: two graphics drivers round the same edge a few levels apart. */
const levelTolerance = 16;

/** The share of a page's pixels that may differ by more. */
const shareTolerance = 0.005;

/** The pages that differ by design, and the share each may: the list says why. */
const expected = {
	index: 0.015, // the Launcher has no "Join a running app", no copies and no keys a browser takes, and two texts say so
	forge: 0.012, // its menu bar is in the window and its keys are Ctrl's, as on Windows and Linux; on a Mac they're the Mac's
	"forge-json": 0.012,
};

/** How few colours a page that drew nothing has. */
const blankColours = 8;

/** How long a page has to show its app, and then to settle (its first animations, pictures that decode), in ms. */
const patience = 60000, settling = 2500;

/**
 * An app of the site, read from its page.
 * @param {string} file The page's file.
 * @return {{name: string, folder: string}} The page's name, and the app's folder in examples/.
 */
function appOf(file) {
	const folder = readFileSync(join(site, file), "utf8").match(/data-folder="([^"]*)"/)?.[1];
	return {name: file.replace(/\.html$/, ""), folder};
}

/**
 * Draws an app as the desktop does.
 * @param {{name: string, folder: string}} app The app.
 * @return {Buffer} The picture, a PNG.
 */
function desktop(app) {
	const folder = join(root, "examples", app.folder), picture = join(out, `${app.name}.desktop.png`);
	const file = readdirSync(folder).find((name) => /^app\.(json|lisp)$/.test(name));
	execFileSync(cli, ["render", join(folder, file), "-o", picture, "--size", `${width}x${height}`, "--scale", String(scale)],
		{env: {...process.env, AFFRESCOUI_HIDDEN: "1"}, stdio: ["ignore", "ignore", "pipe"]});
	return readFileSync(picture);
}

/**
 * Opens an app's page and takes its picture once it has settled.
 * @param {object} browser Playwright's browser.
 * @param {string} address The site's address.
 * @param {{name: string}} app The app.
 * @return {Promise<Buffer>} The picture, a PNG.
 */
async function pictured(browser, address, app) {
	const context = await browser.newContext({viewport: {width, height}, deviceScaleFactor: scale, colorScheme: scheme, locale: "en-GB"});
	try {
		const page = await context.newPage();
		await page.goto(`${address}${app.name}.html`);
		await page.waitForSelector('#state[data-state="open"], #state[data-state="failed"], #state[data-state="unsupported"]',
			{state: "attached", timeout: patience});
		const state = await page.getAttribute("#state", "data-state");
		if (state !== "open") throw new Error(`${state}: ${await page.textContent("#state-text")}`);
		await page.waitForTimeout(settling);
		return await page.screenshot();
	} finally {
		await context.close();
	}
}

/**
 * Counts the pixels two pictures differ in; it runs in a page, whose canvas reads them.
 * @param {{one: string, two: string, tolerance: number}} asked The pictures, PNG in base64, and the levels allowed.
 * @return {Promise<{share: number, most: number, box: number[], picture: string}>} The share that differs, the farthest a
 *         channel is, the box around what differs (left, top, right, bottom) and a picture of it: the first, faint, with red over.
 */
async function difference({one, two, tolerance}) {
	const pixels = async (png) => {
		const image = await createImageBitmap(await (await fetch(`data:image/png;base64,${png}`)).blob());
		const context = new OffscreenCanvas(image.width, image.height).getContext("2d");
		context.drawImage(image, 0, 0);
		return context.getImageData(0, 0, image.width, image.height);
	};
	const [first, second] = [await pixels(one), await pixels(two)];
	if (first.width !== second.width || first.height !== second.height)
		throw new Error(`${first.width}x${first.height} on the desktop, ${second.width}x${second.height} in the page`);
	let count = 0, most = 0;
	const box = [first.width, first.height, 0, 0], marked = document.createElement("canvas");
	for (let at = 0; at < first.data.length; at += 4) {
		const off = Math.max(...[0, 1, 2].map((channel) => Math.abs(first.data[at + channel] - second.data[at + channel])));
		most = Math.max(most, off);
		for (let channel = 0; channel < 3; ++channel) first.data[at + channel] = 191 + first.data[at + channel] / 4;
		if (off <= tolerance) continue;
		++count;
		first.data.set([224, 0, 32], at);
		const x = (at / 4) % first.width, y = Math.floor(at / 4 / first.width);
		box[0] = Math.min(box[0], x), box[1] = Math.min(box[1], y), box[2] = Math.max(box[2], x), box[3] = Math.max(box[3], y);
	}
	[marked.width, marked.height] = [first.width, first.height];
	marked.getContext("2d").putImageData(first, 0, 0);
	return {share: count / (first.width * first.height), most, box, picture: marked.toDataURL("image/png").split(",")[1]};
}

/**
 * Counts the colours of a picture, up to a few; it runs in a page.
 * @param {string} png The picture, PNG in base64.
 * @return {Promise<number>} How many.
 */
async function colours(png) {
	const image = await createImageBitmap(await (await fetch(`data:image/png;base64,${png}`)).blob());
	const context = new OffscreenCanvas(image.width, image.height).getContext("2d");
	context.drawImage(image, 0, 0);
	return new Set(new Uint32Array(context.getImageData(0, 0, image.width, image.height).data.buffer)).size;
}

/**
 * Judges one app's picture, and says how it is.
 * @param {object} reader A page that reads pictures.
 * @param {string} kind The browser's name.
 * @param {{name: string, drawn: Buffer|undefined}} app The app, with its desktop picture if there is one.
 * @param {Buffer} seen Its picture in the browser.
 * @return {Promise<{passed: boolean, text: string}>} Whether it passes, and the line to print.
 */
async function judged(reader, kind, app, seen) {
	const two = seen.toString("base64");
	if (!app.drawn) {
		const drew = await reader.evaluate(colours, two) > blankColours;
		return {passed: drew, text: drew ? "opens" : "opens, and draws nothing"};
	}
	const {share, most, box, picture} = await reader.evaluate(difference, {one: app.drawn.toString("base64"), two, tolerance: levelTolerance});
	writeFileSync(join(out, `${app.name}.${kind}.off.png`), Buffer.from(picture, "base64"));
	const designed = expected[app.name];
	return {
		passed: share <= (designed ?? shareTolerance),
		text: `${(share * 100).toFixed(3).padStart(7)}% differs, by at most ${most}${share > 0 ? `, within ${box.join(" ")}` : ""}` +
			(designed ? ` (${designed * 100}% by design)` : ""),
	};
}

/**
 * Compares every app in one browser, and prints a line for each.
 * @param {string} kind "chromium" or "webkit".
 * @param {string} address The site's address.
 * @param {{name: string, folder: string, drawn: Buffer|undefined}[]} apps The apps, with their desktop pictures if there are any.
 * @return {Promise<number>} How many are past the tolerance, or didn't open.
 */
async function compared(kind, address, apps) {
	const browser = await playwright[kind].launch(), reader = await browser.newPage();
	let failed = 0;
	for (const app of apps) {
		try {
			const seen = await pictured(browser, address, app);
			writeFileSync(join(out, `${app.name}.${kind}.png`), seen);
			const {passed, text} = await judged(reader, kind, app, seen);
			failed += passed ? 0 : 1;
			console.log(`${passed ? "ok  " : "FAIL"} ${kind.padEnd(8)} ${app.name.padEnd(16)} ${text}`);
		} catch (error) {
			++failed;
			console.log(`FAIL ${kind.padEnd(8)} ${app.name.padEnd(16)} ${error.message.split("\n")[0]}`);
		}
	}
	await browser.close();
	return failed;
}

mkdirSync(out, {recursive: true});
const only = option("only", "").split(",").filter(Boolean), notation = option("notation", "");
const apps = readdirSync(site).filter((file) => file.endsWith(".html")).map(appOf)
	.filter(({name, folder}) => folder && (only.length === 0 || only.includes(name)) && (!notation || folder.endsWith(`/${notation}`)));
if (apps.length === 0) throw new Error(`no app's page in ${site}`);
if (!process.argv.includes("--open")) for (const app of apps) app.drawn = desktop(app);

const server = spawn("python3", [join(root, "tools/web/serve.py"), site, "--port", "0"], {stdio: ["ignore", "pipe", "inherit"]});
try {
	const address = (await createInterface({input: server.stdout})[Symbol.asyncIterator]().next()).value;
	let failed = 0;
	for (const kind of option("browser", "chromium,webkit").split(",")) failed += await compared(kind, address, apps);
	console.log(failed ? `${failed} failed (the tolerance: ${shareTolerance * 100}% of the pixels off by more than ${levelTolerance}).` : "Every page passes.");
	process.exitCode = failed ? 1 : 0;
} finally {
	server.kill();
}
