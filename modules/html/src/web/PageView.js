/**
 * @file
 * The page's side of an app shown as elements (PageView.cpp is the program's): what lies between the program's memory
 * and web/view.js, which the page's own script brings as `Module.page`:
 * `{open(options)}`, which makes a view (createView()) with the options given here.
 */

addToLibrary({
	$affrescoElements__deps: ["$UTF8ToString", "$stringToNewUTF8", "free"],
	$affrescoElements: {
		/** What createView() gave. */
		view: null,
		/** How many bytes of the program's memory a picture has a pixel. */
		pixel: 4,

		/** A picture of the program's, drawn on a canvas that isn't in the page. */
		picture(self, id) {
			const place = _affresco_elements_picture(self, Number(id));
			if (!place) return null;
			const [pixels, width, height] = HEAPU32.subarray(place >> 2, (place >> 2) + 3);
			const canvas = document.createElement("canvas");
			canvas.width = width;
			canvas.height = height;
			const data = new Uint8ClampedArray(HEAPU8.slice(pixels, pixels + width * height * affrescoElements.pixel));
			canvas.getContext("2d").putImageData(new ImageData(data, width, height), 0, 0);
			return canvas;
		},
		/** Gives the program what the person did, and says whether it reached something. */
		input(self, input) {
			const text = stringToNewUTF8(JSON.stringify(input));
			const reached = _affresco_elements_input(self, text);
			_free(text);
			return reached !== 0;
		},
	},

	/** Whether the page asked for elements. */
	affresco_elements_wanted: () => typeof Module["page"]?.open === "function" ? 1 : 0,

	affresco_elements_open__deps: ["$affrescoElements"],
	/** Makes the page's view. */
	affresco_elements_open: (self) => {
		affrescoElements.view = Module["page"].open({
			onInput: (input) => affrescoElements.input(self, input),
			picture: (id) => affrescoElements.picture(self, id),
		});
	},
	affresco_elements_close__deps: ["$affrescoElements"],
	/** Takes the elements away. */
	affresco_elements_close: () => {
		affrescoElements.view?.destroy();
		affrescoElements.view = null;
	},
	affresco_elements_font__deps: ["$affrescoElements"],
	/** Gives the page a font of the program's. */
	affresco_elements_font: (name, bytes, size) =>
		affrescoElements.view?.addFonts([{name: UTF8ToString(name), bytes: HEAPU8.slice(bytes, bytes + size).buffer}]),
	affresco_elements_show__deps: ["$affrescoElements"],
	/** Shows a whole tree, or changes the one that is shown. */
	affresco_elements_show: (text, whole) => {
		const read = JSON.parse(UTF8ToString(text));
		if (whole) affrescoElements.view?.replace(read);
		else affrescoElements.view?.apply(read);
	},
	affresco_elements_copy__deps: ["$UTF8ToString"],
	/** Puts what the app copied on the system's clipboard, where the browser lets a page do it. */
	affresco_elements_copy: (text) => {
		navigator.clipboard?.writeText(UTF8ToString(text)).catch(() => {}); // refused: the app keeps its own copy
	},
});
