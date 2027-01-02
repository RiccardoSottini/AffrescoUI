/// @file
/// html::report(): how a page shows each kind of panel.

#include "affresco/html/PageReader.hpp"
#include "affresco/render/Calendar.hpp"
#include "affresco/render/CanvasView.hpp"
#include "affresco/render/Carousel.hpp"
#include "affresco/render/CodeInput.hpp"
#include "affresco/render/ColorPicker.hpp"
#include "affresco/render/Controls.hpp"
#include "affresco/render/CurvesEditor.hpp"
#include "affresco/render/DiffView.hpp"
#include "affresco/render/Drawer.hpp"
#include "affresco/render/GpuSurface.hpp"
#include "affresco/render/GradientEditor.hpp"
#include "affresco/render/GraphView.hpp"
#include "affresco/render/ImageView.hpp"
#include "affresco/render/Label.hpp"
#include "affresco/render/PathView.hpp"
#include "affresco/render/Split.hpp"
#include "affresco/render/Stack.hpp"
#include "affresco/render/TableView.hpp"
#include "affresco/render/Tabs.hpp"
#include "affresco/render/TextEditor.hpp"
#include "affresco/render/TimelineView.hpp"
#include "affresco/render/TreeView.hpp"

#include "Builder.hpp"

#include <algorithm>
#include <array>
#include <typeindex>
#include <typeinfo>
#include <unordered_map>

namespace affresco::html {

namespace {

/// What a part loses when it is only drawn.
constexpr std::string_view drawnLoss =
    "its text isn't read or found part by part, and typing composes no characters (an input method)";

/// What a page does with each kind of panel this module knows, by its exact type: a subclass may draw anything.
/// @return The reports.
const std::unordered_map<std::type_index, PartReport>& known() {
	static const std::unordered_map<std::type_index, PartReport> reports{
	    {typeid(Panel), {}},
	    {typeid(Stack), {}},
	    {typeid(Grid), {}},
	    {typeid(Label), {}},
	    {typeid(Drawer), {}},
	    {typeid(TextArea), {}},
	    {typeid(CodeInput), {}},
	    {typeid(Toggle), {}},
	    {typeid(Slider), {}},
	    {typeid(ImageView), {}},
	    {typeid(PathView), {}},
	    {typeid(Split), {}},
	    {typeid(Tabs), {Fidelity::Simplified, "a strip of tabs", "dragging a tab by touch"}},
	    {typeid(Carousel), {Fidelity::Simplified, "a carousel", "turning its pages with a swipe"}},
	    {typeid(ListView), {Fidelity::Simplified, "a list", "the highlight of a search's matches, dragging by touch"}},
	    {typeid(TreeView), {Fidelity::Simplified, "a tree", "the highlight of a search's matches, dragging by touch"}},
	    {typeid(TableView), {Fidelity::Simplified, "a table", "resizing a column by touch"}},
	    {typeid(Calendar), {Fidelity::Drawn, "a calendar", drawnLoss}},
	    {typeid(CanvasView), {Fidelity::Drawn, "a canvas", drawnLoss}},
	    {typeid(ColorPicker), {Fidelity::Drawn, "a colour picker", drawnLoss}},
	    {typeid(CurvesEditor), {Fidelity::Drawn, "a curves editor", drawnLoss}},
	    {typeid(GradientEditor), {Fidelity::Drawn, "a gradient editor", drawnLoss}},
	    {typeid(DiffView), {Fidelity::Drawn, "a comparison of texts", drawnLoss}},
	    {typeid(GraphView), {Fidelity::Drawn, "a node graph", drawnLoss}},
	    {typeid(TimelineView), {Fidelity::Drawn, "a timeline", drawnLoss}},
	};
	return reports;
}

} // namespace

bool isTextField(const Panel& panel) {
	const auto* editor = dynamic_cast<const TextEditor*>(&panel);
	return editor && !editor->showsLineNumbers();
}

PartReport report(const Panel& panel) {
	if(const auto found = known().find(typeid(panel)); found != known().end()) {
		PartReport part = found->second;
		const auto* path = dynamic_cast<const PathView*>(&panel);
		if(path && path->feather() > 1.0f) part = {Fidelity::Simplified, "a path", "its soft edge"};
		if(panel.isSnapshot() && part.fidelity == Fidelity::Element) // drawn into a picture by the graphics card
			part = {Fidelity::Simplified, "a part shown small elsewhere", "its small picture, which stays empty"};
		return part;
	}
	if(dynamic_cast<const SurfaceView*>(&panel))
		return {Fidelity::Boxed, "a view drawn by the graphics card", "the whole picture: only its name is shown"};
	if(isTextField(panel)) return {Fidelity::Simplified, "a text editor", "colours, folds, marks and several cursors"};
	if(dynamic_cast<const TextEditor*>(&panel)) return {Fidelity::Drawn, "a code editor", drawnLoss};
	return {Fidelity::Drawn, "a part that draws itself", drawnLoss};
}

} // namespace affresco::html
