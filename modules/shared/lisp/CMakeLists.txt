# lisp: the language (README.md): reader, compiler, machine, its own functions, programs and their pure build
affrescoui_module(lisp
	# reader/: text into forms
	src/reader/Reader.cpp
	src/reader/ReaderForms.cpp
	src/reader/FormCache.cpp
	# compiler/: forms into instructions
	src/compiler/Compiler.cpp
	src/compiler/CompilerForms.cpp
	src/compiler/CompilerBindings.cpp
	src/compiler/CompilerLowering.cpp
	src/compiler/CompilerLoweringCalls.cpp
	# machine/: values, the heap and the machine
	src/machine/Marks.cpp
	src/machine/Value.cpp
	src/machine/Definitions.cpp
	src/machine/DefinitionsData.cpp
	src/machine/DefForms.cpp
	src/machine/Authors.cpp
	src/machine/Namespaces.cpp
	src/machine/Hints.cpp
	src/machine/Machine.cpp
	src/machine/Tree.cpp
	src/machine/Interpreter.cpp
	# natives/: the language's own functions, in C++
	src/natives/CoreNumbers.cpp
	src/natives/CoreCollections.cpp
	src/natives/CoreText.cpp
	src/natives/CoreViews.cpp
	src/natives/CoreSequences.cpp
	src/natives/CoreStrings.cpp
	src/natives/CoreSets.cpp
	# library/: the language's functions written in itself
	src/library/Library.cpp
	src/library/Prelude.cpp
	src/library/PreludeForms.cpp
	src/library/PreludeFunctions.cpp
	# program/: programs and the documents that hold them
	src/program/Forms.cpp
	src/program/Program.cpp
	src/program/TreeParts.cpp
	src/program/Rebuild.cpp
	src/program/Redefine.cpp
	src/program/Document.cpp
	src/program/DocumentKeywords.cpp
	src/program/DocumentOrigins.cpp
	# edit/: gestures written into a program's source text
	src/edit/SourceForms.cpp
	src/edit/Children.cpp
	src/edit/Keywords.cpp
	src/edit/States.cpp)
target_link_libraries(affrescoui_lisp PUBLIC affrescoui::core affrescoui::notation nlohmann_json::nlohmann_json)
# A program that runs whatever links the language gets the 8 MiB main-thread stack of macOS and Linux, which the depth
# limits are set against: Windows gives 1 MiB, and MSVC's frames are larger, so 32 nested actions (a program calling
# a step that calls the program back) overflowed it before the limit stopped them
if(MSVC)
	target_link_options(affrescoui_lisp INTERFACE /STACK:8388608)
elseif(MINGW)
	target_link_options(affrescoui_lisp INTERFACE LINKER:--stack,8388608)
endif()
