#pragma once

/// @file
/// Osteria's source, edited as text: how the tests of a change make the next version.

#include "Osteria.hpp"

#include <stdexcept>

namespace affresco::server::test {

/// Edits a server's source.
class Edited {
public:
	/// Starts from the example's.
	Edited() : source_{{"format", serverFormat}, {"version", 1}, {"program", osteria()->document().at("program")}} {}

	/// A definition's text. @param area Its area, "" at the root. @param file Its file. @param name Its name. @return
	/// It.
	json& text(const std::string& area, const std::string& file, const std::string& name) {
		json& files = area.empty() ? source_["program"] : source_["program"][area];
		return files[file][name];
	}
	/// Replaces a piece of a definition. @param area Its area. @param file Its file. @param name Its name.
	/// @param was The piece, which must be there. @param is What takes its place. @return This.
	Edited& replace(const std::string& area, const std::string& file, const std::string& name, const std::string& was,
	                const std::string& is) {
		std::string text = this->text(area, file, name).get<std::string>();
		const std::size_t at = text.find(was);
		if(at == std::string::npos) throw std::runtime_error("no '" + was + "' in " + name + ": " + text);
		this->text(area, file, name) = text.replace(at, was.size(), is);
		return *this;
	}
	/// Puts a definition. @param area Its area. @param file Its file. @param name Its name. @param is Its text.
	/// @return This.
	Edited& put(const std::string& area, const std::string& file, const std::string& name, const std::string& is) {
		text(area, file, name) = is;
		return *this;
	}
	/// Takes a definition out. @param area Its area. @param file Its file. @param name Its name. @return This.
	Edited& drop(const std::string& area, const std::string& file, const std::string& name) {
		(area.empty() ? source_["program"] : source_["program"][area])[file].erase(name);
		return *this;
	}
	/// It as a program. @return It.
	[[nodiscard]] std::shared_ptr<const Program> program() const {
		return std::make_shared<const Program>(source_, "c2");
	}
	/// The document. @return It.
	[[nodiscard]] const json& source() const { return source_; }

private:
	json source_; ///< The document.
};

} // namespace affresco::server::test
