#pragma once
/// @file
/// The example apps as the tests read them: an app's built document, and one of an app's feature packages.

#include <affresco/affresco.hpp>
#include <affresco/lisp/Document.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace affresco::test {

/// The document an example's program builds, without the program: a plain screen document, for the tests that change a
/// large document and need none of its program's functions.
/// @param app The example's folder under examples/, e.g. "flow".
/// @return It.
[[nodiscard]] inline json builtExample(const std::string& app) {
	json document = json::parse(Screen::fromApp(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / app / "lisp", {},
	                                            Screen::History::InMemory)
	                                .documentJson());
	document.erase("program");
	return document;
}

/// A document written in Lisp as data: an app.lisp, a feature.lisp, a part.
/// @param path The file.
/// @return Its value.
/// @throws std::runtime_error if it can't be read.
[[nodiscard]] inline json lispDocument(const std::filesystem::path& path) {
	std::ifstream file(path, std::ios::binary);
	if(!file) throw std::runtime_error("can't read " + path.string());
	return lisp::readDocument(std::string(std::istreambuf_iterator<char>(file), {}), path);
}

/// One of an example's feature packages that is data alone, unsigned.
/// @param app The example's folder under examples/, e.g. "forge".
/// @param feature The package's folder under its features/, e.g. "word-count".
/// @return Its manifest.
/// @throws std::runtime_error if it can't be read.
[[nodiscard]] inline json examplePackage(const std::string& app, const std::string& feature) {
	json manifest = lispDocument(std::filesystem::path(AFFRESCOUI_EXAMPLES_DIRECTORY) / app / "lisp" / "features" /
	                             feature / "feature.lisp");
	manifest.erase("signature");
	return manifest;
}

} // namespace affresco::test
