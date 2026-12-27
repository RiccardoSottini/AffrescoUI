/**
 * @file
 * The page's side of touch in a browser (WebTouch.cpp is the program's): the fingers on the canvas, the page's own
 * on-screen keyboard through a field that isn't seen, what covers the canvas's edges, and the kind of device. An
 * Emscripten library file, linked into every program with the render module, so any page that shows one has it: no
 * script of the page's own, and no inline style or script a content security policy would refuse.
 *
 * What is typed goes to the program and nowhere else: nothing here logs, stores or sends it.
 */

addToLibrary({
	$affrescoTouch__deps: ["$stringToNewUTF8", "free"],
	$affrescoTouch: {
		/** What each window (by its address) listens with: see listen(). */
		windows: new Map(),

		/** The spaces a field starts with, so that the keyboard always has something to delete. */
		padding: 16,
		/** The most characters a field gathers before it starts again: a keyboard's corrections look at a few words. */
		longest: 400,
		/** The most characters of a paste the program is handed; no app keeps as many. */
		mostPasted: 1 << 24,

		/** GLFW's codes of the keys that type nothing, by `KeyboardEvent.code`. */
		keys: {
			Escape: 256, Enter: 257, Tab: 258, Backspace: 259, Insert: 260, Delete: 261, ArrowRight: 262, ArrowLeft: 263,
			ArrowDown: 264, ArrowUp: 265, PageUp: 266, PageDown: 267, Home: 268, End: 269, F1: 290, F2: 291, F3: 292,
			F4: 293, F5: 294, F6: 295, F7: 296, F8: 297, F9: 298, F10: 299, F11: 300, F12: 301, NumpadEnter: 335,
		},
		/** GLFW's codes of the keys that type, by `KeyboardEvent.code`, for shortcuts; letters and digits are worked out. */
		typingKeys: {
			Space: 32, Quote: 39, Comma: 44, Minus: 45, Period: 46, Slash: 47, Semicolon: 59, Equal: 61, BracketLeft: 91,
			Backslash: 92, BracketRight: 93, Backquote: 96,
		},

		/** How a field asks for its keyboard, by TextEntry (affresco/render/Touch.hpp). */
		fields: [
			null,
			{tag: "input", type: "text", inputmode: "text", autocapitalize: "none"},
			{tag: "textarea", inputmode: "text", autocapitalize: "sentences"},
			{tag: "textarea", inputmode: "text", autocapitalize: "none", autocorrect: "off"},
			{tag: "input", type: "text", inputmode: "numeric", autocapitalize: "none", autocorrect: "off"},
			{tag: "input", type: "password", inputmode: "text", autocapitalize: "none", autocorrect: "off"},
		],

		/** GLFW's code of a key, or 0: one that types nothing, or with `typing` any. On-screen keyboards give no code. */
		keyOf(event, typing) {
			const plain = affrescoTouch.keys[event.code] ?? affrescoTouch.keys[event.key];
			if (plain !== undefined || !typing) return plain ?? 0;
			const named = /^(?:Key([A-Z])|(?:Digit|Numpad)([0-9]))$/.exec(event.code);
			if (named) return (named[1] ?? named[2]).charCodeAt(0);
			return affrescoTouch.typingKeys[event.code] ?? 0;
		},
		/** GLFW's modifier bits of an event. */
		modsOf(event) {
			return (event.shiftKey ? 1 : 0) | (event.ctrlKey ? 2 : 0) | (event.altKey ? 4 : 0) | (event.metaKey ? 8 : 0);
		},

		/**
		 * After a press handled here, which GLFW's port doesn't see: it fills the clipboard on the frame after one of its
		 * own, as browsers want a person's press for it.
		 */
		pressed() {
			if (typeof GLFW3 !== "undefined") requestAnimationFrame(GLFW3.executeDeferredActions);
		},

		/** Starts listening for a window; its canvas is the program's. */
		listen(window_) {
			const canvas = Module["canvas"] ?? document.getElementById("canvas");
			if (!canvas) return;
			const state = {window: window_, canvas, stop: [], area: "", probe: null,
				field: null, replaced: null, entry: 0, text: "", composing: false, hiding: false, held: new Map()};
			affrescoTouch.windows.set(window_, state);
			const on = (target, type, listener, options) => {
				if (!target) return;
				target.addEventListener(type, listener, options);
				state.stop.push(() => target.removeEventListener(type, listener, options));
			};
			canvas.style.setProperty("touch-action", "none"); // the page neither scrolls nor zooms from the canvas
			canvas.style.setProperty("-webkit-user-select", "none");
			canvas.style.setProperty("-webkit-touch-callout", "none");
			// Before every other listener (GLFW's port has some), and theirs never run: a touch comes once
			["touchstart", "touchmove", "touchend", "touchcancel"].forEach((type, phase) =>
				on(window, type, (event) => affrescoTouch.touched(state, event, phase), {capture: true, passive: false}));
			const measure = () => affrescoTouch.measure(state);
			on(window, "resize", measure);
			on(window, "orientationchange", measure);
			on(window.visualViewport, "resize", measure);
			on(window.visualViewport, "scroll", measure);
			const shape = new ResizeObserver(measure); // the canvas follows the page a moment later
			shape.observe(canvas);
			state.stop.push(() => shape.disconnect());
			const coarse = matchMedia("(pointer: coarse)");
			const kind = () => _affresco_touch_device(window_, !coarse.matches ? 0 : Math.min(screen.width, screen.height) < 600 ? 2 : 1);
			on(coarse, "change", kind);
			// The browser covers nothing of its own window with an element of no size, whose padding tells its insets
			state.probe = document.createElement("div");
			const look = {position: "fixed", visibility: "hidden", "pointer-events": "none", width: "0", height: "0", top: "0", left: "0"};
			for (const side of ["top", "right", "bottom", "left"]) look["padding-" + side] = `env(safe-area-inset-${side}, 0px)`;
			for (const [name, value] of Object.entries(look)) state.probe.style.setProperty(name, value);
			document.body.appendChild(state.probe);
			kind();
			measure();
		},
		/** Stops listening for a window. */
		forget(window_) {
			const state = affrescoTouch.windows.get(window_);
			if (!state) return;
			affrescoTouch.windows.delete(window_);
			for (const stop of state.stop) stop();
			state.field?.remove();
			state.probe?.remove();
		},

		/** Hands the fingers an event is about to the program. */
		touched(state, event, phase) {
			// Those of who explores the accessible layer, over the canvas, are the app's too (Access.js)
			const own = (target) => target === state.canvas || (target instanceof Node && affrescoTouch.layerOf?.(state.window)?.contains(target));
			if (!own(event.target)) return;
			if (event.cancelable) event.preventDefault(); // no scroll, no zoom, no mouse events for the same touch
			event.stopImmediatePropagation();
			const box = state.canvas.getBoundingClientRect();
			for (const touch of event.changedTouches)
				if (own(touch.target))
					_affresco_touch_point(state.window, phase, touch.identifier, touch.clientX - box.left, touch.clientY - box.top, event.timeStamp / 1000);
			if (phase === 2) affrescoTouch.pressed();
		},

		/** Tells the program what covers the canvas's edges: the device's insets, and the on-screen keyboard. */
		measure(state) {
			const box = state.canvas.getBoundingClientRect(), insets = getComputedStyle(state.probe);
			const inset = (side) => parseFloat(insets.getPropertyValue("padding-" + side)) || 0;
			let top = inset("top") - box.top, bottom = inset("bottom") - (innerHeight - box.bottom);
			const seen = window.visualViewport;
			if (seen && Math.abs(seen.scale - 1) < 0.01) { // zoomed in, the page is looked at in part: nothing covers it
				top = Math.max(top, seen.offsetTop - box.top);
				bottom = Math.max(bottom, box.bottom - (seen.offsetTop + seen.height));
			}
			const area = [top, inset("right") - (innerWidth - box.right), bottom, inset("left") - box.left]
				.map((side) => Math.max(Math.round(side), 0));
			if (state.area === String(area)) return;
			state.area = String(area);
			_affresco_touch_safe_area(state.window, ...area);
		},

		/** The field that shows the keyboard for what is typed, made the first time. */
		fieldFor(state, entry) {
			if (state.field && state.entry === entry) return state.field;
			const {tag, ...attributes} = affrescoTouch.fields[entry];
			const field = document.createElement(tag);
			const asked = {...attributes, autocomplete: "off", spellcheck: "false", tabindex: "-1", "aria-label": "Text"};
			for (const [name, value] of Object.entries(asked)) field.setAttribute(name, value);
			// At the top, so that the browser needn't move the page to show it; 16px, so that it needn't zoom in
			const look = {position: "fixed", top: "0", left: "0", width: "1px", height: "1px", margin: "0", padding: "0", border: "0",
				outline: "none", opacity: "0", resize: "none", "font-size": "16px", "caret-color": "transparent", "pointer-events": "none"};
			for (const [name, value] of Object.entries(look)) field.style.setProperty(name, value);
			field.addEventListener("input", (event) => {
				if (state.field !== field) return;
				affrescoTouch.edited(state, event.isComposing || state.composing);
			});
			field.addEventListener("paste", (event) => { // whole, past the field, which only knows what is typed
				const text = event.clipboardData?.getData("text/plain") ?? "";
				if (text === "" || state.field !== field) return;
				event.preventDefault();
				affrescoTouch.paste(state, text);
			});
			field.addEventListener("compositionstart", () => { state.composing = true; });
			field.addEventListener("compositionend", () => {
				state.composing = false;
				if (state.field === field) affrescoTouch.edited(state, false);
			});
			field.addEventListener("keydown", (event) => affrescoTouch.keyed(state, event, true));
			field.addEventListener("keyup", (event) => affrescoTouch.keyed(state, event, false));
			field.addEventListener("blur", () => {
				for (const [key, mods] of state.held.values()) _affresco_touch_key(state.window, key, 0, mods);
				state.held.clear();
				// Not when another tab or window took the focus: the field still has the page's
				if (state.field === field && !state.hiding && document.activeElement !== field) _affresco_touch_keyboard_hidden(state.window);
			});
			const previous = state.field;
			state.field = field;
			state.entry = entry;
			(state.canvas.parentNode ?? document.body).appendChild(field);
			state.replaced = previous; // removed once the new one has the focus, so that the keyboard stays
			return field;
		},
		/** Starts a field again, with nothing typed in it but the spaces it needs. */
		restart(state) {
			state.composing = false;
			state.text = " ".repeat(affrescoTouch.padding);
			state.field.value = state.text;
			state.field.setSelectionRange(state.text.length, state.text.length);
		},
		/** Shows the keyboard; the touch that asks is being handled, as browsers want. */
		show(window_, entry) {
			const state = affrescoTouch.windows.get(window_);
			if (!state) return;
			const field = affrescoTouch.fieldFor(state, entry);
			field.focus({preventScroll: true});
			if (state.replaced) {
				const replaced = state.replaced;
				state.replaced = null;
				replaced.remove();
			}
			affrescoTouch.restart(state);
			// Hidden with the system's own button, the keyboard left the field its focus
			if (navigator.virtualKeyboard?.show) navigator.virtualKeyboard.show();
		},
		/** Hides the keyboard, and gives the keys back to the page. */
		hide(window_) {
			const state = affrescoTouch.windows.get(window_);
			if (!state?.field) return;
			state.hiding = true;
			state.field.value = "";
			state.text = "";
			state.field.blur();
			state.hiding = false;
		},

		/** Turns what changed in the field into the keys and characters that would have typed it. */
		edited(state, composing) {
			const before = Array.from(state.text), after = Array.from(state.field.value);
			let same = 0;
			while (same < before.length && same < after.length && before[same] === after[same]) ++same;
			// The spaces it starts with stand for what was there before: deleting any of them deletes one character
			const spaces = Math.min(affrescoTouch.padding, before.length);
			let deleted = before.length - Math.max(same, spaces) + (same < spaces ? 1 : 0);
			let typed = after.slice(same);
			if (same < spaces && after.length >= before.length) { // typed among them: the caret was moved there
				deleted = 0;
				typed = after.slice(same, same + after.length - before.length);
			}
			state.text = state.field.value;
			for (let i = 0; i < deleted; ++i) affrescoTouch.press(state, 259, 0);
			let lines = false;
			// A keyboard's own clipboard fills the field: a block of text, whose line feeds are no presses of Enter
			if (typed.length > affrescoTouch.longest || typed.lastIndexOf("\n", typed.length - 2) >= 0 && typed.length > 1) {
				affrescoTouch.paste(state, typed.join(""));
				typed = [];
				lines = true;
			}
			for (const character of typed) {
				if (character === "\n") {
					affrescoTouch.press(state, 257, 0);
					lines = true;
				} else {
					_affresco_touch_char(state.window, character.codePointAt(0));
				}
			}
			if (composing || state.entry === 0 || document.activeElement !== state.field) return;
			if (lines || after.length < affrescoTouch.padding / 4 || after.length > affrescoTouch.longest) affrescoTouch.restart(state);
		},
		/** Hands pasted text to the program in one call. */
		paste(state, text) {
			const bytes = stringToNewUTF8(text.slice(0, affrescoTouch.mostPasted));
			_affresco_touch_paste(state.window, bytes);
			_free(bytes);
		},
		/** Presses and lets go of a key. */
		press(state, key, mods) {
			_affresco_touch_key(state.window, key, 1, mods);
			_affresco_touch_key(state.window, key, 0, mods);
		},
		/** Hands a key of a real keyboard to the program, unless the field types it. */
		keyed(state, event, down) {
			if (event.isComposing || event.keyCode === 229) return; // the input method's: the field changes
			const held = state.held.get(event.code);
			if (!down) {
				if (!held) return;
				state.held.delete(event.code);
				_affresco_touch_key(state.window, held[0], 0, affrescoTouch.modsOf(event));
				return;
			}
			const command = (event.ctrlKey || event.metaKey) && !event.getModifierState("AltGraph");
			const key = affrescoTouch.keyOf(event, command);
			if (key === 0 || (key === 259 && !command && !event.altKey)) return; // it types, or deletes: the field changes
			if (command && event.code === "KeyV") return;                          // pasted into the field, which changes
			event.preventDefault();
			const mods = affrescoTouch.modsOf(event);
			state.held.set(event.code, [key, mods]);
			_affresco_touch_key(state.window, key, event.repeat ? 2 : 1, mods);
			affrescoTouch.pressed();
			if (key === 257 || key === 335) affrescoTouch.restart(state); // a line is over: no correction reaches back into it
		},
	},

	affresco_touch_listen__deps: ["$affrescoTouch"],
	affresco_touch_listen: (window_) => affrescoTouch.listen(window_),
	affresco_touch_forget__deps: ["$affrescoTouch"],
	affresco_touch_forget: (window_) => affrescoTouch.forget(window_),
	affresco_touch_show_keyboard__deps: ["$affrescoTouch"],
	affresco_touch_show_keyboard: (window_, entry) => affrescoTouch.show(window_, entry),
	affresco_touch_hide_keyboard__deps: ["$affrescoTouch"],
	affresco_touch_hide_keyboard: (window_) => affrescoTouch.hide(window_),
});
