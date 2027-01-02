/// @file
/// The unit tests' entry point: doctest's main, which runs every TEST_CASE in tests/unit, with the shipped kits
/// and themes installed (modules/ui/themes), as a program's entry point installs them. Many tests hand the library a
/// built document as a file, so reading one is open here; the tests of its refusal close it.
///
/// Usage: affrescoui_unit_tests [doctest options], e.g. `--test-case="vcs*"` or `--list-test-cases`.

#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include <affresco/notation/Notation.hpp>
#include <affresco/themes/Themes.hpp>

/// Installs the kits and themes, opens built documents in files, then runs the tests.
/// @param argc The argument count.
/// @param argv The arguments (doctest's options).
/// @return doctest's exit status.
int main(int argc, char** argv) {
	affresco::themes::install();
	affresco::notation::readJsonDocuments(true);
	return doctest::Context(argc, argv).run();
}
