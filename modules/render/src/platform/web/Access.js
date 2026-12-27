/**
 * @file
 * The page's side of a window's accessibility tree (WebAccessibility.cpp is the program's): an element for each of the
 * tree's over the canvas, not seen but where it is drawn, with its role, name and state, so that a screen reader, a
 * browser's tools or a password manager read the app and act on it as on any page. The panel being typed in is a real
 * field, so correction, composition, dictation and paste are the browser's own. An Emscripten library file, linked into
 * every program with the render module.
 *
 * Elements are made and changed one attribute at a time, never from markup, and only with the names listed here: a text
 * of the app is only ever text. Nothing is logged, stored or sent; a secret's text is never given to this file.
 */

addToLibrary({
	$affrescoAccess__deps: ["$affrescoTouch", "$stringToNewUTF8", "$UTF8ToString", "free"],
	$affrescoAccess: {
		/** What each window (by its address) has on the page: see open(). */
		windows: new Map(),

		/** AccessibleAction's values (affresco/render/Accessibility.hpp). */
		press: 1, focus: 2, reveal: 64,
		/** Whether the program may give an element an attribute. A function: Emscripten doesn't keep a member's pattern. */
		allows: (name) => /^(?:role|tabindex|aria-[a-z]+)$/.test(name),
		/** How long a new live region waits for its text, in milliseconds: one that comes with it isn't read out. */
		liveDelay: 80,
		/** By when the program has told what became of a slider's value, in milliseconds. */
		answered: 500,
		/** How far down the canvas a phone's field may be, in parts of its height: lower, the page moves to show it. */
		lowest: 0.3,

		/**
		 * Puts a layer over a window's canvas. Returns 0 when there is to be none: the page wants none
		 * (`Module.accessibility` false), or the app is the page's own elements (`Module.page`), which would be read twice.
		 */
		open(window_) {
			const canvas = Module["canvas"] ?? document.getElementById("canvas");
			if (!canvas || Module["accessibility"] === false || Module["page"]) return 0;
			const layer = document.createElement("div");
			const state = {window: window_, canvas, layer, stop: [], elements: new Map(), started: false,
				at: 0, field: 0, selection: [0, 0], moving: false, assisted: false, shown: 0, dismissed: false,
				composing: false, held: new Map(), waiting: 0};
			affrescoAccess.windows.set(window_, state);
			affrescoTouch.layerOf = (of) => affrescoAccess.windows.get(of)?.layer;
			const look = {position: "absolute", margin: "0", padding: "0", border: "0", opacity: "0", overflow: "hidden",
				contain: "strict", "pointer-events": "none", "user-select": "none", "-webkit-user-select": "none",
				font: "16px/1.2 sans-serif", "text-align": "left", "z-index": "0"};
			for (const [name, value] of Object.entries(look)) layer.style.setProperty(name, value);
			layer.style.setProperty("overflow", "clip"); // where it is known: nothing scrolls it, not even a focus
			canvas.after(layer);
			if (!canvas.hasAttribute("role")) canvas.setAttribute("role", "application"); // its keys are the app's
			const on = (target, type, listener, options) => {
				target.addEventListener(type, listener, options);
				state.stop.push(() => target.removeEventListener(type, listener, options));
			};
			const place = () => {
				const box = {left: canvas.offsetLeft, top: canvas.offsetTop, width: canvas.clientWidth, height: canvas.clientHeight};
				for (const [name, value] of Object.entries(box)) layer.style.setProperty(name, value + "px");
			};
			const shape = new ResizeObserver(place);
			shape.observe(canvas);
			state.stop.push(() => shape.disconnect());
			place();
			on(layer, "scroll", () => { layer.scrollTop = layer.scrollLeft = 0; });
			on(layer, "click", (event) => affrescoAccess.clicked(state, event));
			on(layer, "focusin", (event) => affrescoAccess.entered(state, event));
			on(layer, "focusout", (event) => affrescoAccess.left(state, event));
			on(layer, "input", (event) => affrescoAccess.typed(state, event));
			on(layer, "beforeinput", (event) => affrescoAccess.undone(state, event));
			on(layer, "compositionstart", () => { state.composing = true; });
			on(layer, "compositionend", (event) => {
				state.composing = false;
				affrescoAccess.typed(state, event);
			});
			on(layer, "paste", (event) => affrescoAccess.pasted(state, event));
			on(layer, "keydown", (event) => affrescoAccess.keyed(state, event, true));
			on(layer, "keyup", (event) => affrescoAccess.keyed(state, event, false));
			on(document, "selectionchange", () => affrescoAccess.reselected(state));
			// A press of the mouse gave the canvas the page's focus: the field still being typed in takes it back
			on(canvas, "focus", () => {
				if (!state.moving) setTimeout(() => affrescoAccess.settle(state, false), 0);
			});
			// The layer takes no pointer, but for the fingers of who explores with them; a mouse is never one's
			on(window, "pointermove", (event) => {
				if (event.pointerType === "mouse") layer.style.setProperty("pointer-events", "none");
			});
			return 1;
		},
		/** Takes a window's layer off the page. */
		close(window_) {
			const state = affrescoAccess.windows.get(window_);
			if (!state) return;
			affrescoAccess.windows.delete(window_);
			clearTimeout(state.waiting);
			for (const stop of state.stop) stop();
			state.layer.remove();
		},
		/** Whether the fingers are the device's main pointer: its keyboard shows with a field's focus. */
		coarse: () => matchMedia("(pointer: coarse)").matches,
		/** Does something that moves the page's focus, which isn't the person's doing. */
		quietly(state, move) {
			const before = state.moving;
			state.moving = true;
			move();
			state.moving = before;
		},

		/** Changes the elements that aren't as they were (pageChanges() says how they are written). */
		update(window_, changes, follow) {
			const state = affrescoAccess.windows.get(window_);
			if (!state) return;
			const {gone, changed, focus} = JSON.parse(changes);
			const inside = state.layer.contains(document.activeElement);
			affrescoAccess.quietly(state, () => {
				for (const id of gone) {
					state.elements.get(id)?.element.remove();
					state.elements.delete(id);
				}
				for (const change of changed) affrescoAccess.change(state, change);
				for (const {i} of changed) affrescoAccess.arrange(state, state.elements.get(i));
			});
			const title = state.elements.get(1)?.attributes["aria-label"];
			if (title && state.canvas.getAttribute("aria-label") !== title) state.canvas.setAttribute("aria-label", title);
			state.started = true;
			if (state.at !== focus) state.dismissed = false;
			state.at = focus;
			affrescoAccess.settle(state, follow, inside);
		},
		/** Makes an element, or makes it what it became. */
		change(state, {i: id, c: children, a: attributes, t: text = "", b: box, f: field = null}) {
			const kind = !field ? "div" : field.k < 0 ? "input" : affrescoTouch.fields[field.k]?.tag ?? "textarea";
			const type = !field ? "" : field.k < 0 ? "range" : affrescoTouch.fields[field.k]?.type ?? "";
			let entry = state.elements.get(id), old = null;
			if (!entry || entry.kind !== kind || entry.type !== type) {
				old = entry?.element ?? null;
				const element = document.createElement(kind);
				if (type) element.type = type;
				const look = {position: "absolute", "box-sizing": "border-box", margin: "0", padding: "0", border: "0"};
				if (field) Object.assign(look, {font: "inherit", resize: "none", outline: "none",
					"user-select": "text", "-webkit-user-select": "text"});
				for (const [name, value] of Object.entries(look)) element.style.setProperty(name, value);
				entry = {id, element, kind, type, attributes: {}, box: [], text: null, field: null, children: [], late: false};
				entry.late = !old && state.started && "aria-live" in attributes;
				element.affrescoId = id;
				state.elements.set(id, entry);
				if (old) old.replaceWith(element);
				if (id === 1) state.layer.append(element);
			}
			const {element} = entry;
			for (const name of Object.keys(entry.attributes))
				if (!(name in attributes)) element.removeAttribute(name);
			for (const [name, value] of Object.entries(attributes))
				if (entry.attributes[name] !== value && affrescoAccess.allows(name)) element.setAttribute(name, value);
			entry.attributes = attributes;
			["left", "top", "width", "height"].forEach((side, at) => {
				if (entry.box[at] !== box[at]) element.style.setProperty(side, box[at] + "px");
			});
			entry.box = box;
			entry.children = children;
			if (field) affrescoAccess.fill(state, entry, field);
			else entry.own = text;
			if (entry.late) {
				entry.late = false;
				entry.empty = true;
				setTimeout(() => {
					entry.empty = false;
					if (state.elements.get(id) === entry) affrescoAccess.arrange(state, entry);
				}, affrescoAccess.liveDelay);
			}
		},
		/** Makes a field ask for what it takes, and hold what it does. */
		fill(state, entry, field) {
			const {element} = entry, was = entry.field;
			entry.field = field;
			if (field.k < 0) {
				["min", "max", "step"].forEach((name, at) => {
					if (was?.m[at] !== field.m[at]) element.setAttribute(name, field.m[at]);
				});
			} else if (!was || was.k !== field.k) {
				const {tag, type, ...asked} = affrescoTouch.fields[field.k] ?? {};
				element.readOnly = field.k === 0;
				if (tag === "textarea") element.setAttribute("wrap", "off");
				const always = {spellcheck: "false", tabindex: "-1"};
				for (const [name, value] of Object.entries({...asked, ...always})) element.setAttribute(name, value);
			}
			if (field.k < 0) element.tabIndex = -1;
			if (field.p !== undefined && was?.p !== field.p) element.placeholder = field.p;
			if (field.o !== undefined && was?.o !== field.o) element.setAttribute("autocomplete", field.o);
			if (element.disabled !== field.x) element.disabled = field.x;
			if (state.field !== entry.id && element.value !== field.v) element.value = field.v;
		},
		/** Puts an element's text and those in it where they belong, moving as few as it can: a move ends a focus. */
		arrange(state, entry) {
			if (!entry || entry.field || entry.empty) return;
			const {element} = entry, active = document.activeElement;
			if (entry.own && !entry.text) {
				entry.text = document.createTextNode("");
				element.prepend(entry.text);
			}
			if (entry.text && entry.text.data !== entry.own) entry.text.data = entry.own;
			let next = element.firstElementChild;
			for (const id of entry.children) {
				const child = state.elements.get(id)?.element;
				if (!child) continue;
				if (child !== next && child.parentNode === element && child.contains(active)) {
					while (next !== child) { // the others go after it, to be put in their places in turn
						const passed = next;
						next = next.nextElementSibling;
						element.append(passed);
					}
				}
				if (child === next) next = next.nextElementSibling;
				else element.insertBefore(child, next);
			}
		},

		/**
		 * Gives the page's focus to the element with the window's: always to a field, where that shows no keyboard; to
		 * others when the person moves by keyboard, or reads with something that follows it.
		 */
		settle(state, follow, inside = state.layer.contains(document.activeElement)) {
			const active = document.activeElement;
			if (active && active !== document.body && active !== state.canvas && !state.layer.contains(active)) return;
			const entry = state.elements.get(state.at), coarse = affrescoAccess.coarse();
			const field = entry?.field && entry.field.k >= 0 && !entry.field.x;
			const wanted = field ? !state.dismissed && (!coarse || state.shown === state.at || follow || inside)
				: entry && entry.id !== 1 && !entry.field?.x && (follow || state.assisted);
			if (wanted) {
				if (active !== entry.element) affrescoAccess.quietly(state, () => affrescoAccess.enter(state, entry));
			} else if (inside) {
				affrescoAccess.quietly(state, () => coarse ? document.activeElement?.blur() : state.canvas.focus({preventScroll: true}));
			}
		},
		/** Gives an element the page's focus. */
		enter(state, entry) {
			const {element} = entry;
			if (!element.hasAttribute("tabindex")) element.tabIndex = -1;
			if (entry.field && entry.field.k > 0 && affrescoAccess.coarse()) { // where the page needn't move to show it
				const lowest = state.canvas.clientHeight * affrescoAccess.lowest;
				const top = element.getBoundingClientRect().top - state.canvas.getBoundingClientRect().top;
				element.style.setProperty("max-height", `${lowest}px`);
				element.style.setProperty("transform", `translateY(${Math.min(lowest - top, 0)}px)`);
			}
			element.focus({preventScroll: true});
			if (entry.id === state.field) affrescoAccess.select(state, element);
		},
		/** Selects in a field what the engine's does. */
		select(state, element) {
			const [from, to] = state.selection;
			if (document.activeElement !== element || (element.selectionStart === from && element.selectionEnd === to)) return;
			element.setSelectionRange(from, to);
		},
		/** Fills the field being typed in. */
		write(window_, id, text, from, to) {
			const state = affrescoAccess.windows.get(window_), entry = state?.elements.get(id);
			if (!entry?.field) return;
			if (state.field !== id) {
				const before = state.elements.get(state.field);
				state.field = id;
				state.composing = false;
				if (before?.field) before.element.value = before.field.v; // a secret's dots, or a part of a long text
			}
			state.selection = [from, to];
			if (entry.element.value !== text) entry.element.value = text;
			affrescoAccess.select(state, entry.element);
		},
		/** Shows the on-screen keyboard for a field; the touch that asks is being handled, as browsers want. */
		show(window_, id) {
			const state = affrescoAccess.windows.get(window_), entry = state?.elements.get(id);
			if (!entry) return;
			state.shown = id;
			state.dismissed = false;
			affrescoAccess.quietly(state, () => affrescoAccess.enter(state, entry));
			// Hidden with the system's own button, the keyboard left the field its focus
			if (navigator.virtualKeyboard?.show) navigator.virtualKeyboard.show();
		},
		/** Hides it. */
		hide(window_) {
			const state = affrescoAccess.windows.get(window_);
			if (!state) return;
			state.shown = 0;
			if (affrescoAccess.coarse() && state.elements.get(state.field)?.element === document.activeElement)
				affrescoAccess.quietly(state, () => document.activeElement.blur());
		},

		/** The element an event is about, among those of the tree. */
		entryOf(state, event) {
			let element = event.target;
			while (element && element.affrescoId === undefined) element = element.parentElement;
			return element ? state.elements.get(element.affrescoId) : undefined;
		},
		/** Something pressed an element: no pointer does, so it is what reads the page for the person. */
		clicked(state, event) {
			const entry = affrescoAccess.entryOf(state, event);
			if (!entry) return;
			event.preventDefault();
			state.assisted = true;
			if (affrescoAccess.coarse()) state.layer.style.setProperty("pointer-events", "auto"); // found under a finger too
			_affresco_access_act(state.window, entry.id, affrescoAccess.press);
			affrescoTouch.pressed();
		},
		/** Something else than this file gave an element the page's focus. */
		entered(state, event) {
			if (state.moving) return;
			const entry = affrescoAccess.entryOf(state, event);
			if (!entry || entry.id === state.at) return;
			state.assisted = true;
			if (!_affresco_access_act(state.window, entry.id, affrescoAccess.focus))
				_affresco_access_act(state.window, entry.id, affrescoAccess.reveal);
		},
		/** The page's focus left an element. */
		left(state, event) {
			for (const [key, mods] of state.held.values()) _affresco_touch_key(state.window, key, 0, mods);
			state.held.clear();
			const entry = affrescoAccess.entryOf(state, event);
			entry?.element.style.removeProperty("max-height");
			entry?.element.style.removeProperty("transform");
			const active = document.activeElement;
			if (state.moving || !entry?.field || active === event.target || event.relatedTarget) return; // or another window took it
			if (!affrescoAccess.coarse()) return;
			state.dismissed = true; // the keyboard's own button: the field shows it again when it is tapped
			state.shown = 0;
			_affresco_touch_keyboard_hidden(state.window);
		},

		/** Hands a text to the program. */
		tell(text, call) {
			const bytes = stringToNewUTF8(text);
			call(bytes);
			_free(bytes);
		},
		/** A field was edited, or a slider moved. */
		typed(state, event) {
			const entry = affrescoAccess.entryOf(state, event);
			if (!entry?.field) return;
			const {element, id, field} = entry;
			if (field.k < 0) {
				affrescoAccess.tell(element.value, (bytes) => _affresco_access_value(state.window, id, bytes));
				setTimeout(() => { // what the program made of it: it may have taken another
					if (entry.field && element.value !== entry.field.v) element.value = entry.field.v;
				}, affrescoAccess.answered);
			} else if (id === state.field) {
				const composing = event.type === "input" && (event.isComposing || state.composing);
				affrescoAccess.tell(element.value, (bytes) =>
					_affresco_access_edited(state.window, bytes, element.selectionEnd ?? element.value.length, composing ? 1 : 0));
			}
		},
		/** The browser's own undo (a menu, a phone that is shaken): the engine has the history. */
		undone(state, event) {
			const redo = event.inputType === "historyRedo";
			if (!redo && event.inputType !== "historyUndo") return;
			event.preventDefault();
			_affresco_access_undo(state.window, redo ? 1 : 0);
		},
		/** A paste, whole: a field would cut it to a line, and give it back a character at a time. */
		pasted(state, event) {
			const text = event.clipboardData?.getData("text/plain") ?? "";
			event.preventDefault();
			event.stopPropagation();
			if (text !== "") affrescoTouch.paste(state, text);
		},
		/** The person, or what helps them, selects something else in the field. */
		reselected(state) {
			const element = document.activeElement;
			if (state.moving || state.composing || !element || element !== state.elements.get(state.field)?.element) return;
			const from = element.selectionStart, to = element.selectionEnd;
			if (from === state.selection[0] && to === state.selection[1]) return;
			state.selection = [from, to];
			_affresco_access_selected(state.window, from, to);
		},
		/** Hands a key to the program, as the canvas would have; a field types what it can itself. */
		keyed(state, event, down) {
			event.stopPropagation(); // from the window's own listener, which knows only the canvas
			if (event.isComposing || event.keyCode === 229) return; // the input method's: the field changes
			const mods = affrescoTouch.modsOf(event), held = state.held.get(event.code);
			if (!down) {
				if (!held) return;
				state.held.delete(event.code);
				_affresco_touch_key(state.window, held[0], 0, mods);
				return;
			}
			const command = (event.ctrlKey || event.metaKey) && !event.getModifierState("AltGraph");
			const apple = /^(?:Mac|iP)/.test(navigator.platform);
			if (event.code === "KeyV" && command && (apple ? event.metaKey : event.ctrlKey)) return; // it pastes
			const entry = affrescoAccess.entryOf(state, event), element = entry?.element;
			const writes = entry?.field?.k > 0 && entry.id === state.field;
			const key = affrescoTouch.keyOf(event, true);
			const character = !command && Array.from(event.key).length === 1 ? event.key : "";
			if (writes && key === 259 && !command && !event.altKey && element.selectionEnd > 0) return; // the field deletes it
			if (key !== 0) {
				state.held.set(event.code, [key, mods]);
				_affresco_touch_key(state.window, key, event.repeat ? 2 : 1, mods);
				affrescoTouch.pressed(); // a copy fills the clipboard now, not when the mouse next moves
			}
			if (writes && (character !== "" || key === 0)) return; // the field types it
			if (key === 0 && character === "") return;
			event.preventDefault();
			if (character !== "") _affresco_touch_char(state.window, character.codePointAt(0));
		},
	},

	affresco_access_open__deps: ["$affrescoAccess"],
	affresco_access_open: (window_) => affrescoAccess.open(window_),
	affresco_access_close__deps: ["$affrescoAccess"],
	affresco_access_close: (window_) => affrescoAccess.close(window_),
	affresco_access_update__deps: ["$affrescoAccess"],
	affresco_access_update: (window_, changes, follow) => affrescoAccess.update(window_, UTF8ToString(changes), follow !== 0),
	affresco_access_field__deps: ["$affrescoAccess"],
	affresco_access_field: (window_, id, text, from, to) => affrescoAccess.write(window_, id, UTF8ToString(text), from, to),
	affresco_access_show__deps: ["$affrescoAccess"],
	affresco_access_show: (window_, id) => affrescoAccess.show(window_, id),
	affresco_access_hide__deps: ["$affrescoAccess"],
	affresco_access_hide: (window_) => affrescoAccess.hide(window_),
});
