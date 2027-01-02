/// @file
/// The export step: export, which draws nodes of the screen as a file the person saves: a vector PDF of one page
/// per node (the export module), a PNG of each node, or the glTF of one scene node (scene3d). Snapshot nodes make good
/// pages: they are laid out at their own size and never shown in the window.

#include "ViewEngine.hpp"
#include "FileSteps.hpp"
#include "InterfaceRunners.hpp"

#include "affresco/export/PdfDocument.hpp"
#include "affresco/imaging/Codec.hpp"
#include "affresco/scene3d/Gltf.hpp"
#include "affresco/scene3d/SceneJson.hpp"
#include "affresco/scene3d/SceneView.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace affresco::format {

namespace {

constexpr std::size_t maxPages = 2000;   ///< The most pages one export draws.
constexpr std::size_t maxPictures = 500; ///< The most PNG files one export writes, one a node.

/// The nodes to draw, by their ids.
/// @param s The step.
/// @param engine The runtime, which has a window.
/// @return The laid-out panels, in order.
std::vector<Panel*> pagesOf(const Running& s, const ViewEngine& engine) {
	const json ids = s.list(s.step.value("pages", json()), s.where + ".pages");
	if(!ids.is_array() || ids.empty() || ids.size() > maxPages)
		fail(s.where + ".pages", "must be a list of 1 to 2000 node ids");
	std::vector<Panel*> pages;
	for(const json& id : ids) {
		const std::string text = string(id, s.where + ".pages");
		Panel* panel = engine.window->root().findById(text);
		if(panel == nullptr) fail(s.where + ".pages", "there is no node '" + text + "' to draw");
		pages.push_back(panel);
	}
	return pages;
}

/// A page's side in points, as the PDF's limits allow.
/// @param side The side asked for.
/// @return It, from 72 to 14400 (1 inch to 200 inches).
float pageSide(double side) {
	return std::isfinite(side) ? std::clamp(static_cast<float>(side), 72.0f, 14400.0f) : 72.0f;
}

/// The PDF of the pages: each fitted to "size" (in points) if given, else to its own size.
/// @param s The step.
/// @param pages The panels.
/// @param title The document's title.
/// @return The file's bytes.
/// @throws std::runtime_error Past the PDF's limits.
std::vector<std::uint8_t> pdfOf(const Running& s, const std::vector<Panel*>& pages, const std::string& title) {
	std::optional<Vec2> size;
	if(s.step.contains("size")) {
		const json given = s.value("size");
		if(!given.is_array() || given.size() != 2 || !given[0].is_number() || !given[1].is_number())
			fail(s.where + ".size", "must be [width, height] in points");
		size = Vec2{pageSide(given[0].get<double>()), pageSide(given[1].get<double>())};
	}
	PdfDocument document;
	for(const Panel* page : pages)
		document.addPage(*page, size.value_or(Vec2{pageSide(page->frame().width()), pageSide(page->frame().height())}));
	return document.finish(title);
}

/// The PNG of one page, "scale" pixels a window unit (2 by default).
/// @param s The step.
/// @param engine The runtime.
/// @param page The panel.
/// @return The file's bytes, or none if the window draws nothing (headless).
std::vector<std::uint8_t> pngOf(const Running& s, const ViewEngine& engine, Panel& page) {
	double scale = 2.0;
	if(s.step.contains("scale")) {
		const json given = s.value("scale");
		if(!given.is_number() || !(given.get<double>() >= 0.25 && given.get<double>() <= 8.0))
			fail(s.where + ".scale", "must be a number from 0.25 to 8");
		scale = given.get<double>();
	}
	const std::shared_ptr<const Bitmap> bitmap = engine.window->renderToImage(page, static_cast<float>(scale));
	if(!bitmap) return {};
	std::vector<std::uint8_t> rgba(bitmap->pixels().begin(), bitmap->pixels().end());
	for(std::size_t i = 0; i + 3 < rgba.size(); i += 4) // straight alpha, as imaging keeps it
		if(const unsigned alpha = rgba[i + 3]; alpha != 0 && alpha != 255)
			for(std::size_t c = 0; c < 3; ++c)
				rgba[i + c] = static_cast<std::uint8_t>(std::min(255U, (rgba[i + c] * 255U + alpha / 2) / alpha));
	const imaging::DecodedImage image = imaging::imageFromRgba(bitmap->width(), bitmap->height(), rgba, {});
	return imaging::encodeImageFile(*image.image, imaging::ImageFileFormat::png, std::nullopt);
}

/// The glTF of one scene node: what it shows, with the "animations" given (clips' JSON) if any.
/// @param s The step.
/// @param view The scene node.
/// @param warnings Receives what the file leaves out (textures).
/// @return The file's bytes.
/// @throws std::exception If the clips are malformed.
std::vector<std::uint8_t> gltfOf(const Running& s, const scene3d::SceneView& view, std::vector<std::string>& warnings) {
	const std::vector<scene3d::AnimationClip> clips = s.step.contains("animations")
	                                                      ? scene3d::clipsFromJson(s.value("animations"))
	                                                      : std::vector<scene3d::AnimationClip>{};
	const std::string text = scene3d::exportGltf(view.scene(), view.assets(), clips, &warnings);
	return {text.begin(), text.end()};
}

/// Runs onError at once, with error {code "export", message}.
/// @param s The step.
/// @param message What went wrong.
void exportFailed(const Running& s, const std::string& message) {
	viewOf(s).report("AffrescoUI screen: export: " + message);
	const Followers followers = followersOf(s);
	followers.outcome->vars = json{{"error", {{"code", "export"}, {"message", message}}}};
	followers.failed();
}

/// Draws the files of an export: one PDF of every page, one PNG a page, or the glTF of a scene node. Reports
/// the failure (exportFailed()) when one can't be drawn.
/// @param s The step.
/// @param engine Its engine.
/// @param kind "pdf", "png" or "gltf".
/// @param pages The nodes to draw.
/// @param title The PDF's title.
/// @param view The scene node, for a glTF.
/// @param warnings Filled in with the glTF's warnings.
/// @return The files, none of them empty, or nothing if the export failed.
std::vector<std::vector<std::uint8_t>> drawFiles(const Running& s, const ViewEngine& engine, const std::string& kind,
                                                 const std::vector<Panel*>& pages, const std::string& title,
                                                 const scene3d::SceneView* view, std::vector<std::string>& warnings) {
	std::vector<std::vector<std::uint8_t>> files;
	try {
		if(kind == "png")
			for(Panel* page : pages) files.push_back(pngOf(s, engine, *page));
		else files.push_back(kind == "pdf" ? pdfOf(s, pages, title) : gltfOf(s, *view, warnings));
	} catch(const std::exception& error) {
		exportFailed(s, error.what());
		return {};
	}
	if(std::ranges::any_of(files, [](const std::vector<std::uint8_t>& file) { return file.empty(); })) {
		exportFailed(s, "the window draws nothing");
		return {};
	}
	return files;
}

/// What an export step asks for: what it draws, the PDF's title and the file's name.
struct ExportAsked {
	std::string kind = {};  ///< "pdf", "png" or "gltf".
	std::string title = {}; ///< The PDF's title.
	std::string name = {};  ///< The file's name, its extension not added yet.
};

/// Reads and checks what an export step asks for.
/// @param s The step.
/// @return It.
/// @throws DocumentError If it is wrong.
ExportAsked exportAsked(const Running& s) {
	ExportAsked asked;
	asked.kind = string(s.value("export"), s.where + ".export");
	if(asked.kind != "pdf" && asked.kind != "png" && asked.kind != "gltf")
		fail(s.where + ".export", R"(must be "pdf", "png" or "gltf")");
	asked.title = s.step.contains("title") ? string(s.value("title"), s.where + ".title") : "Untitled";
	if(asked.title.size() > 1000) fail(s.where + ".title", "is longer than 1000 bytes");
	asked.name = s.step.contains("name") ? string(s.value("name"), s.where + ".name") : asked.title;
	return asked;
}

/// Saves an export's files where the person chooses, then runs onDone with result {name, pages, bytes} (and
/// the glTF's warnings).
/// @param s The step.
/// @param asked What it asked for.
/// @param files The files drawn.
/// @param pages How many nodes they draw.
/// @param warnings The glTF's warnings.
void saveExport(const Running& s, const ExportAsked& asked, std::vector<std::vector<std::uint8_t>> files,
                std::size_t pages, const std::vector<std::string>& warnings) {
	const std::string& kind = asked.kind;
	std::size_t size = 0;
	for(const std::vector<std::uint8_t>& file : files) size += file.size();
	std::string name = asked.name;
	if(!name.ends_with("." + kind)) name += "." + kind;
	json result = {{"pages", pages}, {"bytes", size}};
	if(kind == "gltf") result["warnings"] = warnings;
	saveSeriesAfterEvent(s, std::move(files), suggestedFileName(name, "Untitled." + kind),
	                     {kind == "pdf"   ? "PDF"
	                      : kind == "png" ? "PNG"
	                                      : "glTF",
	                      {kind}},
	                     std::move(result));
}

/// "export": "pdf", "png" or "gltf" of the "pages", saved where the person chooses, named after "name" (or
/// "title"), then onDone with result {name, pages, bytes} (and the glTF's warnings; several PNGs, one a page, are
/// numbered beside the chosen name and named in {files}).
/// @param s The step.
/// @return true.
bool exportFile(const Running& s) {
	s.steps.checkControl(s.where);
	const ExportAsked asked = exportAsked(s);
	const std::string& kind = asked.kind;
	const ViewEngine& engine = viewOf(s);
	if(!engine.window || dialogRefused(s)) return true; // a check or a preview: nothing to draw
	const std::vector<Panel*> pages = pagesOf(s, engine);
	if(kind == "gltf" && pages.size() != 1) fail(s.where + ".pages", "a glTF file is of one node");
	if(kind == "png" && pages.size() > maxPictures) fail(s.where + ".pages", "a PNG export draws at most 500 nodes");
	const auto* view = dynamic_cast<const scene3d::SceneView*>(pages.front());
	if(kind == "gltf" && view == nullptr) {
		exportFailed(s, "a glTF file is of a scene node");
		return true;
	}
	std::vector<std::string> warnings;
	std::vector<std::vector<std::uint8_t>> files = drawFiles(s, engine, kind, pages, asked.title, view, warnings);
	if(!files.empty()) saveExport(s, asked, std::move(files), pages.size(), warnings);
	return true;
}

/// Runs an export step.
/// @param s The step.
/// @return std::nullopt if it isn't one, else whether to keep going.
std::optional<bool> runExportStep(const Running& s) {
	if(!s.step.contains("export")) return std::nullopt;
	return exportFile(s);
}

} // namespace

StepGroupRunner exportSteps() noexcept { return runExportStep; }

} // namespace affresco::format
