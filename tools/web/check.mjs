/**
 * @file
 * Opens every app of the built site (tools/web/build.sh) in a headless Chrome, allows what it asks for, and checks that
 * the app then draws: the scenarios play under Node, which has no canvas (web/README.md, "Checking").
 *
 *   node tools/web/check.mjs [SITE]     SITE defaults to build-web/site; CHROME names the browser; needs Node 22
 */
import {spawn} from "node:child_process";
import {existsSync, mkdtempSync, readdirSync, readFileSync, rmSync} from "node:fs";
import {createServer} from "node:http";
import {tmpdir} from "node:os";
import {basename, join} from "node:path";
import {setTimeout as sleep} from "node:timers/promises";
import {fileURLToPath} from "node:url";

const site = process.argv[2] ?? fileURLToPath(new URL("../../build-web/site", import.meta.url));
const chrome = process.env.CHROME ?? ["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
	"/usr/bin/google-chrome", "/usr/bin/chromium"].find(existsSync);
const types = {html: "text/html", js: "text/javascript", css: "text/css", wasm: "application/wasm", svg: "image/svg+xml"};

/** The longest a page may take to start, or to open its app, in milliseconds. */
const patience = 15000;

/** How many pages are open at once. */
const atOnce = 4;

/** Serves the site's own files, by name. */
const server = createServer((request, response) => {
	const name = basename(new URL(request.url, "http://site").pathname);
	if(!existsSync(join(site, name)) || name === "") return response.writeHead(404).end();
	response.writeHead(200, {"Content-Type": types[name.split(".").pop()] ?? "application/octet-stream"});
	response.end(readFileSync(join(site, name)));
});

/**
 * Connects to Chrome's debugging pipe, and answers a function that sends it a command.
 * @param browser Chrome, started with --remote-debugging-pipe.
 * @param onEvent Called with each event.
 * @return The function: method, parameters and session in, the result out.
 */
function connect(browser, onEvent) {
	const waiting = new Map();
	let last = 0, text = "";
	browser.stdio[4].setEncoding("utf8").on("data", (chunk) => {
		const messages = (text + chunk).split("\0");
		text = messages.pop();
		for(const message of messages.map((line) => JSON.parse(line))) {
			if(!message.id) onEvent(message);
			else if(message.error) waiting.get(message.id).reject(new Error(message.error.message));
			else waiting.get(message.id).resolve(message.result);
		}
	});
	return (method, params = {}, sessionId = undefined) => new Promise((resolve, reject) => {
		waiting.set(++last, {resolve, reject});
		browser.stdio[3].write(JSON.stringify({id: last, method, params, sessionId}) + "\0");
	});
}

/**
 * Opens a page, presses "Allow selected" and waits for the app to draw.
 * @param send Sends Chrome a command (connect()).
 * @param url The page.
 * @param said Where what each page writes to its console goes, by session.
 * @return Why it failed (nothing if it didn't), and what it wrote.
 */
async function check(send, url, said) {
	const {targetId} = await send("Target.createTarget", {url: "about:blank"});
	const {sessionId} = await send("Target.attachToTarget", {targetId, flatten: true});
	const lines = [];
	said.set(sessionId, lines);
	const tell = (method, params) => send(method, params, sessionId);
	const ask = async (expression) => (await tell("Runtime.evaluate", {expression, returnByValue: true})).result.value;
	const picture = async () => (await tell("Page.captureScreenshot")).data;
	// A window that is gone leaves its canvas at HTML's own size, 300 by 150
	const drawing = () => ask(`(() => { const canvas = document.getElementById("canvas");
		return document.getElementById("status")?.textContent === "Running." && canvas.width === canvas.clientWidth; })()`);
	/** Whether something comes true, and stays so for a second, before the patience ends. */
	const settles = async (holds) => {
		for(const end = Date.now() + patience; Date.now() < end; await sleep(200))
			if(await holds()) {
				await sleep(1000);
				if(await holds()) return true;
			}
		return false;
	};
	try {
		await tell("Runtime.enable");
		await tell("Page.navigate", {url});
		if(!await settles(drawing)) return {why: "it didn't start", lines};
		const before = await picture();
		const [x, y] = await ask(`(() => { const box = document.getElementById("canvas").getBoundingClientRect();
			return [box.right - 110, box.bottom - 44]; })()`); // "Allow selected", in the prompt's corner
		for(const type of ["mouseMoved", "mousePressed", "mouseReleased"]) {
			await tell("Input.dispatchMouseEvent", {type, x, y, button: type === "mouseMoved" ? "none" : "left", clickCount: 1});
			await sleep(100);
		}
		if(!await settles(async () => await drawing() && await picture() !== before)) return {why: "the app didn't open", lines};
		return {lines};
	} finally {
		await send("Target.closeTarget", {targetId});
	}
}

if(!chrome) throw new Error("no Chrome found: name it in CHROME");
await new Promise((resolve) => server.listen(0, "127.0.0.1", resolve));
const profile = mkdtempSync(join(tmpdir(), "affrescoui-web-"));
const browser = spawn(chrome, ["--headless=new", "--remote-debugging-pipe", `--user-data-dir=${profile}`, "--no-first-run",
	"--enable-unsafe-swiftshader", "--window-size=1400,900", "--force-device-scale-factor=1"], {stdio: ["ignore", "ignore", "ignore", "pipe", "pipe"]});
const said = new Map();
const send = connect(browser, ({method, params, sessionId}) => {
	if(method === "Runtime.consoleAPICalled")
		said.get(sessionId)?.push(params.args.map((part) => part.value ?? part.description).join(" "));
});
const pages = readdirSync(site).filter((name) => name.endsWith(".html") && !["index.html", "device.html"].includes(name));
if(pages.length === 0) throw new Error(`no app's page in ${site}`);
let failed = 0;
/** Checks the pages left, one after another. */
const work = async () => {
	for(let page = pages.shift(); page; page = pages.shift()) {
		const {why, lines} = await check(send, `http://127.0.0.1:${server.address().port}/${page}`, said);
		console.log(`${why ? "FAILED" : "ok    "} ${page}${why ? `: ${why}` : ""}`);
		if(!why) continue;
		++failed;
		for(const line of lines.filter((text) => !text.includes("GLFW error 0"))) console.log(`         ${line}`);
	}
};
await Promise.all(Array.from({length: atOnce}, work));
await Promise.all([new Promise((resolve) => browser.once("exit", resolve)), send("Browser.close")]);
rmSync(profile, {recursive: true, force: true, maxRetries: 5});
server.close();
server.closeAllConnections();
process.exitCode = failed ? 1 : 0;
