/**
 * @file
 * Shows an app as elements of the page (modules/ui/html/README.md): applies the changes the engine sends, and gives back
 * what the person does. The engine may be a program of this page (WebAssembly) or on the other end of a connection:
 * this file knows only the changes (affresco/html/Page.hpp, encode()) and the input (affresco/html/View.hpp,
 * decodeInput()).
 *
 * Nothing it gets is ever read as markup, a script or an address: elements come from createElement() with a name from
 * the list below, texts are textContent, attributes are those of the list below, and styles go through the CSSOM.
 */

/** The elements a change may add, by their name: true for those of SVG. */
const tags = new Map([
	...["div", "span", "button", "input", "textarea", "h2", "ul", "li", "nav", "main", "table", "tr", "th", "td", "dialog", "canvas"]
		.map((name) => [name, false]),
	...["svg", "path", "rect", "text"].map((name) => [name, true]),
]);

/** The attributes a change may set as they are. None of them is an address, a style or a script. */
const attributes = new Set([
	"role", "type", "aria-label", "aria-description", "title", "placeholder", "min", "max", "step", "maxlength", "readonly",
	"inputmode", "spellcheck", "dir", "tabindex", "aria-hidden", "aria-expanded", "aria-selected", "aria-pressed",
	"aria-disabled", "aria-live", "aria-level", "aria-sort", "aria-multiselectable", "aria-posinset", "aria-setsize", "open",
	"data-link", "data-part", "d", "x", "y", "width", "height", "rx", "fill", "fill-rule", "stroke", "stroke-width",
	"stroke-linejoin", "stroke-linecap", "stroke-dasharray", "stroke-miterlimit", "transform",
]);

/** The attributes that say what an element is now, set once everything else is in place. */
const live = new Set(["value", "checked", "data-scroll-left", "data-scroll-top", "data-image"]);

/** The bit of an input's `mods` for this machine's command key: Cmd on a Mac, Control elsewhere (Input::mods). */
const commandBit = 16;
const isMac = /Mac|iPhone|iPad/.test(navigator.platform);

/** The chords left to the browser: its own find, address bar, reload, tabs, windows and zoom. */
const browserChords = new Set(["f", "l", "r", "t", "w", "n", "q", "+", "-", "=", "0"]);

/** How many pictures are kept before those that nothing shows are let go. */
const picturesKept = 64;

/**
 * The modifier keys held in an event, as Input's `mods` says them.
 * @param {MouseEvent|KeyboardEvent} event The event.
 * @return {number} The bits.
 */
function modsOf(event) {
	const command = isMac ? event.metaKey : event.ctrlKey, other = isMac ? event.ctrlKey : event.metaKey;
	return (event.shiftKey ? 1 : 0) | (other ? (isMac ? 2 : 8) : 0) | (event.altKey ? 4 : 0) | (command ? commandBit : 0);
}

/** Whether an element is one to type text in. */
const isField = (element) => element?.localName === "textarea" || (element?.localName === "input" && ["text", "password"].includes(element.type));

/** Whether an element is one whose value the browser changes when it is pressed. */
const isNative = (element) => element.localName === "input" && ["checkbox", "range"].includes(element.type);

/** How many characters, as the engine counts them, the first units of a text are. */
const characters = (text, units) => Array.from(text.slice(0, units)).length;

/**
 * Shows an app's elements in an element of the page.
 * @param {HTMLElement} root The element, of the class "affresco-view" and with a size of its own.
 * @param {object} options What it needs.
 * @param {function(object): (boolean|undefined)} options.onInput Gets what the person did, as decodeInput() reads it.
 * May answer whether it reached something: false leaves a key to the browser; Tab is left to it unless it is true.
 * @param {function(string): (CanvasImageSource|Promise<CanvasImageSource>|null)} [options.picture] The picture with an id.
 * @param {Array<{name: string, bytes: ArrayBuffer}>} [options.fonts] The fonts the styles name, if the page's style sheet
 * hasn't them.
 * @param {boolean} [options.adopt] Take over the elements already in the root (html::markup()), by their `data-id`.
 * @return {{apply: function(Array), replace: function(Array), addFonts: function(Array), destroy: function()}} What to
 * call with the changes, with a whole tree, with more fonts, and at the end.
 */
export function createView(root, options) {
	const elements = new Map(); // id → element
	const ids = new WeakMap(); // element → id
	const pictures = new Map(); // id → picture, or its promise
	const pending = new Map(); // element → what to set once the rest is in place
	const places = new WeakMap(); // element → where the engine has it scrolled to
	const masked = new WeakSet(); // password fields that show as many stars as the engine's text has characters
	const stop = new AbortController();
	const pointer = {id: 0, touch: false, down: false, button: 0};
	let composing = null, ownFocus = false, moved = null, frame = 0, focus = null;
	const send = (input) => options.onInput(input);

	/* Applying */

	const elementOf = (id) => {
		const element = elements.get(id);
		if (!element) throw new Error("no element " + id);
		return element;
	};
	const later = (element, name, value) => {
		if (!pending.has(element)) pending.set(element, new Map());
		pending.get(element).set(name, value);
	};
	const setAttribute = (element, name, value) => {
		if (live.has(name)) return later(element, name, value);
		if (!attributes.has(name)) return;
		if (value === null) element.removeAttribute(name);
		else element.setAttribute(name, value);
	};
	const setStyle = (element, name, value) => {
		if (value === null) element.style.removeProperty(name);
		else if (!/url\s*\(|image-set/i.test(value)) element.style.setProperty(name, value); // no style loads anything
	};
	const build = ([id, tag, named, styles, content]) => {
		if (!tags.has(tag)) throw new Error("no element is called " + tag);
		const element = tags.get(tag) ? document.createElementNS("http://www.w3.org/2000/svg", tag) : document.createElement(tag);
		if (tag === "button") element.type = "button";
		if (tag === "input" || tag === "textarea") element.autocomplete = "off";
		elements.set(id, element);
		ids.set(element, id);
		for (const [name, value] of Object.entries(named)) setAttribute(element, name, value);
		for (const [name, value] of Object.entries(styles)) setStyle(element, name, value);
		if (typeof content === "string") element.textContent = content;
		else for (const child of content) element.appendChild(build(child));
		return element;
	};
	const forget = (element) => {
		for (const gone of [element, ...element.querySelectorAll("*")]) {
			elements.delete(ids.get(gone));
			pending.delete(gone);
		}
	};
	const setValue = (element, value) => {
		if (composing === element) return later(element, "value", value); // the end of the composition sets it
		const text = value ?? "";
		if (element.type === "password") {
			if (element.value.length === text.length) return;
			element.value = text;
			if (text !== "") masked.add(element);
			return;
		}
		if (element.value === text) return;
		if (!isField(element) || document.activeElement !== element) {
			element.value = text;
			return;
		}
		// The caret stays before what was after it, or else where it was
		const end = element.selectionEnd, after = element.value.slice(end);
		element.value = text;
		const caret = text.endsWith(after) ? text.length - after.length : Math.min(end, text.length);
		element.setSelectionRange(caret, caret);
	};
	const scrollTo = (element, name, axis, value) => {
		element.setAttribute(name, "");
		const to = Number(value ?? 0);
		if (Math.abs(element[axis] - to) >= 1) element[axis] = to;
		places.set(element, {left: element.scrollLeft, top: element.scrollTop});
	};
	const paint = async (canvas, id) => {
		canvas.dataset.image = id ?? "";
		if (id === null || !options.picture) return;
		if (!pictures.has(id)) pictures.set(id, options.picture(id));
		const picture = await pictures.get(id);
		if (!picture || canvas.dataset.image !== id) return; // it shows another since
		canvas.width = picture.naturalWidth ?? picture.width;
		canvas.height = picture.naturalHeight ?? picture.height;
		canvas.getContext("2d").drawImage(picture, 0, 0);
	};
	const settle = {
		value: setValue,
		checked: (element, value) => { element.checked = value === "true"; },
		"data-scroll-left": (element, value) => scrollTo(element, "data-scroll-left", "scrollLeft", value),
		"data-scroll-top": (element, value) => scrollTo(element, "data-scroll-top", "scrollTop", value),
		"data-image": paint,
	};
	const setFocus = (id) => {
		ownFocus = true;
		const element = elements.get(id);
		if (element && element !== document.activeElement) element.focus({preventScroll: true});
		else if (id === 0 && root.contains(document.activeElement)) document.activeElement.blur();
		ownFocus = false;
	};
	/** Sets what waited for the rest to be in place: values, scrolling, pictures, the focus. */
	const flush = () => {
		for (const [element, values] of [...pending]) {
			pending.delete(element);
			for (const [name, value] of values) settle[name](element, value);
		}
		if (focus !== null) setFocus(focus);
		focus = null;
		if (pictures.size <= picturesKept) return;
		const shown = new Set([...root.querySelectorAll("canvas")].map((canvas) => canvas.dataset.image));
		for (const id of [...pictures.keys()]) if (!shown.has(id)) pictures.delete(id);
	};
	const move = (parent, id, before) => {
		// Moving an element takes its focus and its scrolling, unless the browser can move it as it is
		const to = elementOf(parent), element = elementOf(id), next = before ? elementOf(before) : null;
		if (to.moveBefore) return to.moveBefore(element, next);
		const focused = element.contains(document.activeElement) ? document.activeElement : null;
		to.insertBefore(element, next);
		for (const scroller of [element, ...element.querySelectorAll("[data-scroll-top], [data-scroll-left]")]) {
			const place = places.get(scroller);
			if (place) scroller.scrollTo(place.left, place.top);
		}
		if (focused) setFocus(ids.get(focused));
	};
	const changes = {
		remove: (id) => {
			const element = elementOf(id);
			forget(element);
			element.remove();
		},
		add: (parent, before, tree) => elementOf(parent).insertBefore(build(tree), before ? elementOf(before) : null),
		move,
		text: (id, text) => { elementOf(id).textContent = text; },
		attribute: (id, name, value) => setAttribute(elementOf(id), name, value),
		style: (id, name, value) => setStyle(elementOf(id), name, value),
		focus: (id) => { focus = id; },
	};
	const apply = (patches) => {
		for (const [kind, ...values] of patches) {
			if (!Object.hasOwn(changes, kind)) throw new Error("no change is called " + kind);
			changes[kind](...values);
		}
		flush();
	};
	const replace = (tree) => {
		elements.clear();
		pending.clear();
		root.replaceChildren(build(tree));
		flush();
	};
	const addFonts = (fonts) => {
		for (const {name, bytes} of fonts) document.fonts.add(new FontFace(name, bytes));
	};
	/** Takes over the elements that are there: their classes' styles become their own, as later changes set those. */
	const adopt = () => {
		const rules = new Map();
		for (const sheet of document.styleSheets)
			for (const rule of sheet.cssRules) {
				const named = /^\.(s\d+)\.\1\.\1$/.exec(rule.selectorText ?? "");
				if (named) rules.set(named[1], rule.style);
			}
		for (const body of root.querySelectorAll("tbody:not([data-id])")) body.replaceWith(...body.childNodes); // the parser's own
		for (const element of root.querySelectorAll("[data-id]")) {
			const id = Number(element.dataset.id), style = rules.get(element.getAttribute("class"));
			elements.set(id, element);
			ids.set(element, id);
			if (style) {
				for (const name of style) element.style.setProperty(name, style.getPropertyValue(name));
				element.removeAttribute("class");
			}
			if (element.type === "password" && element.value !== "" && element.value === element.defaultValue) masked.add(element);
			if (element.localName === "canvas" && element.dataset.image) later(element, "data-image", element.dataset.image);
			for (const [name, axis] of [["data-scroll-left", "scrollLeft"], ["data-scroll-top", "scrollTop"]])
				if (element.hasAttribute(name)) later(element, name, element[axis] || element.getAttribute(name));
		}
		flush();
	};

	/* Listening */

	const on = (target, type, listener, more) => target.addEventListener(type, listener, {signal: stop.signal, ...more});
	/** The nearest element of the app's an event is on, itself first. */
	const nearest = (target) => {
		let element = target instanceof Element && root.contains(target) ? target : null;
		while (element && element !== root && !ids.has(element)) element = element.parentElement;
		return element === root ? null : element;
	};
	/** An input at an event's place in an element, in the engine's units. */
	const at = (kind, element, event, more) => {
		const box = element.getBoundingClientRect();
		const across = box.width ? (element.offsetWidth || box.width) / box.width : 1;
		const down = box.height ? (element.offsetHeight || box.height) / box.height : 1;
		return {kind, id: ids.get(element), x: (event.clientX - box.left) * across, y: (event.clientY - box.top) * down, mods: modsOf(event), ...more};
	};
	/** Whether an event is on a bar the browser scrolls with. */
	const onBar = ({target, clientX, clientY}) => {
		const box = target.getBoundingClientRect();
		return places.has(target) && (clientX - box.left > target.clientWidth || clientY - box.top > target.clientHeight);
	};
	const isIsland = (element) => element.closest('[data-part="island"]') !== null;

	on(root, "pointerdown", (event) => {
		engineTypesUntil = 0;
		pointer.touch = event.pointerType === "touch";
		const element = nearest(event.target);
		if (!element || ![0, 1].includes(event.button) || onBar(event) || isNative(element)) return;
		if (pointer.touch && !isIsland(element)) return; // a tap comes as a click, and the rest is the browser's scrolling
		Object.assign(pointer, {id: ids.get(element), down: true, button: event.button === 1 ? 2 : 0});
		send(at("press", element, event, {button: pointer.button}));
	});
	// Pressing a control selects no text of the page and moves no focus: the engine says where that goes
	on(root, "mousedown", (event) => {
		const element = nearest(event.target);
		if (!element || isField(element) || isNative(element)) return;
		if (element.closest("button, [tabindex], [role=button], [role=menuitem]")) event.preventDefault();
	});
	const sendMove = () => {
		if (moved) send(moved);
		moved = null;
		frame = 0;
	};
	on(window, "pointermove", (event) => {
		if (!pointer.down && event.pointerType === "touch") return;
		const element = pointer.down ? elements.get(pointer.id) : nearest(event.target);
		if (!element) return;
		moved = at("move", element, event);
		if (!frame) frame = requestAnimationFrame(sendMove);
	});
	const release = (event) => {
		if (!pointer.down) return;
		pointer.down = false;
		if (moved) sendMove();
		// What was pressed may be gone: the button is let go over whatever is there
		const under = () => nearest(document.elementFromPoint(event.clientX, event.clientY)) ?? root.firstElementChild;
		const element = elements.get(pointer.id) ?? under();
		if (element) send(at("release", element, event, {button: pointer.button}));
	};
	on(window, "pointerup", release);
	on(window, "pointercancel", release);
	on(root, "click", (event) => {
		const element = nearest(event.target);
		if (!element || isNative(element)) return;
		if (event.detail === 0) return void send({kind: "activate", id: ids.get(element)}); // a key, or a screen reader
		if (!pointer.touch || isIsland(element)) return;
		send(at("press", element, event));
		send(at("release", element, event));
	});
	on(root, "contextmenu", (event) => {
		const element = nearest(event.target);
		if (!element || isField(element) || String(getSelection())) return; // the browser's own, for the text
		if (send(at("menu", element, event)) !== false) event.preventDefault();
	});
	on(root, "wheel", (event) => {
		const element = nearest(event.target);
		if (!element || event.ctrlKey) return;
		for (let up = element; up && up !== root; up = up.parentElement)
			if (places.has(up) || up.localName === "textarea") return; // the browser scrolls it
		if (!isIsland(element) && root.scrollHeight > root.clientHeight) return; // or the app, larger than its place
		const unit = event.deltaMode === WheelEvent.DOM_DELTA_LINE ? 24 : 1;
		send({kind: "wheel", id: ids.get(element), x: event.deltaX * unit, y: event.deltaY * unit});
		event.preventDefault();
	}, {passive: false});
	const scrolls = new Set();
	const sendScrolls = () => {
		for (const element of scrolls) {
			const place = places.get(element), {scrollLeft: left, scrollTop: top} = element;
			if (!elements.has(ids.get(element)) || (place.left === left && place.top === top)) continue;
			places.set(element, {left, top});
			send({kind: "scroll", id: ids.get(element), x: left, y: top});
		}
		scrolls.clear();
	};
	on(root, "scroll", ({target}) => {
		if (!places.has(target)) return;
		if (scrolls.size === 0) requestAnimationFrame(sendScrolls);
		scrolls.add(target);
	}, {capture: true});

	on(root, "focusin", (event) => {
		const element = nearest(event.target);
		if (element && !ownFocus && !pointer.down) send({kind: "focus", id: ids.get(element)});
	});
	on(root, "beforeinput", (event) => {
		const {target} = event;
		if (!masked.delete(target)) return;
		// What is typed replaces the text whose characters the page doesn't have
		target.value = event.cancelable ? event.data ?? "" : "";
		if (!event.cancelable) return;
		event.preventDefault();
		send({kind: "text", id: ids.get(target), text: target.value});
	});
	on(root, "input", ({target}) => {
		const id = ids.get(target);
		if (id === undefined) return;
		if (target.type === "checkbox") send({kind: "check", id, number: target.checked ? 1 : 0});
		else if (target.type === "range") send({kind: "slide", id, number: Number(target.value)});
		else send({kind: "text", id, text: target.value});
	});
	on(root, "compositionstart", ({target}) => { composing = target; });
	on(root, "compositionend", () => {
		composing = null;
		flush();
	});
	on(root, "paste", (event) => {
		const element = nearest(event.target), text = event.clipboardData?.getData("text/plain");
		if (!element || !text || isField(element)) return;
		send({kind: "text", id: ids.get(element), text});
		event.preventDefault();
	});

	/** Whether a key pressed in a field is the browser's: it types, or moves in the text. */
	const typesIn = (field, {key}, chord) => {
		const several = field.localName === "textarea";
		if (chord) {
			const own = ["a", "c", "x", "v", "arrowleft", "arrowright", "backspace", "delete"];
			return own.includes(key.toLowerCase()) || (!several && ["z", "y"].includes(key.toLowerCase()));
		}
		if (key.length === 1 || ["Dead", "Backspace", "Delete", "ArrowLeft", "ArrowRight", "Home", "End"].includes(key)) return true;
		return several && ["ArrowUp", "ArrowDown", "PageUp", "PageDown"].includes(key);
	};
	/** Whether a key is the browser's, not the app's. */
	const isBrowsers = (element, event, chord) => {
		const {key} = event;
		if (chord && !event.shiftKey && !event.altKey && browserChords.has(key.toLowerCase())) return true;
		if (chord && key.toLowerCase() === "c" && String(getSelection())) return true;
		if (!element) return false;
		if (isField(element)) return typesIn(element, event, chord);
		if (isNative(element)) return !chord && !["Tab", "Escape", "Enter"].includes(key);
		return element.localName === "button" && ["Enter", " "].includes(key);
	};
	/** Until when what is typed goes to the engine, not to the field: it may not have answered the last key (Enter makes
	 * a line, sends a message, or goes to the next field), and a field typed in before that would bring its old text back. */
	let engineTypesUntil = 0;
	const quiet = 500;
	const typeInEngine = (event, element, chord) => {
		if (event.timeStamp > engineTypesUntil || event.key === "Shift") return false;
		const plain = !event.ctrlKey && !event.metaKey;
		if (plain && event.key.length === 1) send({kind: "character", text: event.key});
		else if (plain && ["Backspace", "Delete"].includes(event.key)) send({kind: "key", id: 0, key: event.key, mods: modsOf(event), repeated: event.repeat});
		else {
			if (typesIn(element, event, chord)) engineTypesUntil = 0; // the field's own caret moves
			return false;
		}
		engineTypesUntil = event.timeStamp + quiet;
		event.preventDefault();
		return true;
	};
	on(document, "keydown", (event) => {
		if (event.isComposing || event.keyCode === 229 || event.defaultPrevented) return;
		const element = nearest(event.target);
		if (!element && event.target !== document.body && event.target !== root) return; // the page's own
		const chord = isMac ? event.metaKey : event.ctrlKey;
		if (element && isField(element) && typeInEngine(event, element, chord)) return;
		if (isBrowsers(element, event, chord)) return;
		if (event.key === "Enter" && element?.dataset.link) {
			send({kind: "activate", id: ids.get(element)});
			return event.preventDefault();
		}
		const input = {kind: "key", id: element ? ids.get(element) : 0, key: event.code || event.key, mods: modsOf(event), repeated: event.repeat};
		if (element?.localName === "textarea" && event.timeStamp > engineTypesUntil) { // the engine edits where the caret is
			input.start = characters(element.value, element.selectionStart);
			input.end = characters(element.value, element.selectionEnd);
		}
		if (element && isField(element) && !["Shift", "Control", "Alt", "Meta"].includes(event.key)) engineTypesUntil = event.timeStamp + quiet;
		let used = send(input);
		if (event.key.length === 1 && !event.ctrlKey && !event.metaKey) {
			send({kind: "character", text: event.key});
			used = true;
		}
		if (event.key === "Tab" ? used === true : used !== false) event.preventDefault();
	});

	const measured = new ResizeObserver(() => {
		if (root.clientWidth && root.clientHeight) send({kind: "resize", x: root.clientWidth, y: root.clientHeight});
	});
	addFonts(options.fonts ?? []);
	if (options.adopt) adopt();
	measured.observe(root);
	return {
		apply,
		replace,
		addFonts,
		destroy() {
			stop.abort();
			measured.disconnect();
			cancelAnimationFrame(frame);
			elements.clear();
			root.replaceChildren();
		},
	};
}

/**
 * What a program of this page needs to show its app as elements (its Module's `page`: PageView.js).
 * @param {HTMLElement} container What the app fills, in place of its canvas.
 * @return {{open: function(object): object}} Makes the view, with createView()'s options.
 */
export function pageIn(container) {
	return {
		open(options) {
			const root = document.createElement("div");
			root.className = "affresco-view";
			root.style.setProperty("width", "100%");
			root.style.setProperty("height", "100%");
			container.replaceChildren(root);
			return createView(root, options);
		},
	};
}
