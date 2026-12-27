/**
 * @file
 * The page's side of an app shown as elements (PageView.cpp is the program's): what lies between the program's memory
 * and web/view.js, which the page's own script brings as `Module.page`:
 * `{open(options)}`, which makes a view (createView()) with the options given here.
 */

addToLibrary({
	$affrescoPage__deps: ["$UTF8ToString", "$stringToNewUTF8", "free"],
	$affrescoPage: {
		/** What createView() gave. */
		view: null,
		/** How many bytes of the program's memory a picture has a pixel. */
		pixel: 4,

		/** A picture of the program's, drawn on a canvas that isn't in the page. */
		picture(self, id) {
			const place = _affresco_page_picture(self, Number(id));
			if (!place) return null;
			const [pixels, width, height] = HEAPU32.subarray(place >> 2, (place >> 2) + 3);
			const canvas = document.createElement("canvas");
			canvas.width = width;
			canvas.height = height;
			const data = new Uint8ClampedArray(HEAPU8.slice(pixels, pixels + width * height * affrescoPage.pixel));
			canvas.getContext("2d").putImageData(new ImageData(data, width, height), 0, 0);
			return canvas;
		},
		/** Gives the program what the person did, and says whether it reached something. */
		input(self, input) {
			const text = stringToNewUTF8(JSON.stringify(input));
			const reached = _affresco_page_input(self, text);
			_free(text);
			return reached !== 0;
		},
	},

	/** Whether the page asked for elements. */
	affresco_page_wanted: () => typeof Module["page"]?.open === "function" ? 1 : 0,

	affresco_page_open__deps: ["$affrescoPage"],
	/** Makes the page's view. */
	affresco_page_open: (self) => {
		affrescoPage.view = Module["page"].open({
			onInput: (input) => affrescoPage.input(self, input),
			picture: (id) => affrescoPage.picture(self, id),
		});
	},
	affresco_page_close__deps: ["$affrescoPage"],
	/** Takes the elements away. */
	affresco_page_close: () => {
		affrescoPage.view?.destroy();
		affrescoPage.view = null;
	},
	affresco_page_font__deps: ["$affrescoPage"],
	/** Gives the page a font of the program's. */
	affresco_page_font: (name, bytes, size) =>
		affrescoPage.view?.addFonts([{name: UTF8ToString(name), bytes: HEAPU8.slice(bytes, bytes + size).buffer}]),
	affresco_page_show__deps: ["$affrescoPage"],
	/** Shows a whole tree, or changes the one that is shown. */
	affresco_page_show: (text, whole) => {
		const read = JSON.parse(UTF8ToString(text));
		if (whole) affrescoPage.view?.replace(read);
		else affrescoPage.view?.apply(read);
	},
	affresco_page_copy__deps: ["$UTF8ToString"],
	/** Puts what the app copied on the system's clipboard, where the browser lets a page do it. */
	affresco_page_copy: (text) => {
		navigator.clipboard?.writeText(UTF8ToString(text)).catch(() => {}); // refused: the app keeps its own copy
	},
});
