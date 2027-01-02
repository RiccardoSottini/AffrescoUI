/// @file
/// From an infrastructure's source to what its document holds (Builder.hpp).

#include "Builder.hpp"
#include "Durations.hpp"

#include <affresco/data/Model.hpp>
#include <affresco/net/WebSocketFrames.hpp> // isUtf8

#include <algorithm>
#include <array>
#include <optional>
#include <string>
#include <utility>

namespace affresco::infrastructure {

using server::failAt;
using server::Form;

namespace {

/// The bindings a process may run, by name.
constexpr std::array<std::string_view, 5> bindingNames = {"live", "http", "graphql", "mcp", "clients"};
constexpr std::size_t mostProcesses = 1000; ///< The most of one process.
constexpr std::int64_t dayMs = 86'400'000;  ///< A day.
constexpr const char* deleteAfter = "7d";   ///< The wait before a real delete, unless it is said.

/// A length of time a key holds, already checked. @param options The keys. @param key It. @param otherwise If it isn't
/// said. @return It in ms.
std::int64_t timeIn(const json& options, const char* key, std::int64_t otherwise) {
	const auto found = options.find(key);
	return found == options.end() ? otherwise : millisecondsOf(found->get<std::string>()).value_or(otherwise);
}

/// Whether an address to listen on is this computer's own. @param listen `127.0.0.1:7420`. @return Whether it is.
bool isOwnAddress(std::string_view listen) {
	return listen.starts_with("127.") || listen.starts_with("localhost:") || listen.starts_with("[::1]:");
}

/// What a key holds, as an error says it. @param shape How its value is written. @return It.
std::string_view expected(Shape shape) {
	switch(shape) {
	case Shape::Product:
		return R"(a product: (sqlite "shop.sqlite"))";
	case Shape::Name:
		return "one name";
	case Shape::Names:
		return "a name or a list of names";
	case Shape::Text:
		return "a text";
	case Shape::Flag:
		return "true or false";
	case Shape::Number:
		return "a number from 0";
	case Shape::Count:
		return "a whole number";
	case Shape::Time:
		return R"(a length of time: "30s", "10m", "7d")";
	case Shape::Test:
		return "a test: (<= p99.placeOrder 300)";
	case Shape::Data:
		break;
	}
	return "data";
}

/// Whether data is of a key's shape. @param read The data. @param shape The shape, but Name and Test, which are read
/// from the form. @return Whether it is.
bool fits(const json& read, Shape shape) {
	switch(shape) {
	case Shape::Product:
		return read.is_object() && read.contains("type");
	case Shape::Names:
		return read.is_array() && std::ranges::all_of(read, [](const json& one) { return one.is_string(); });
	case Shape::Text:
		return read.is_string();
	case Shape::Flag:
		return read.is_boolean();
	case Shape::Number:
		return read.is_number() && read >= 0;
	case Shape::Count:
		return read.is_number_integer() && read >= 0;
	case Shape::Time:
		return read.is_string() && millisecondsOf(read.get<std::string>());
	default:
		return true;
	}
}

} // namespace

Infrastructure::Infrastructure(const json& source, const server::Program& program) {
	registerInfrastructureForms();
	Builder(*this, source, program).build();
}

const Resource* Infrastructure::resource(std::string_view name) const noexcept {
	const auto found = std::ranges::find(resources_, name, &Resource::name);
	return found == resources_.end() ? nullptr : &*found;
}

std::set<std::string> bindingsOf(const server::Program& program) {
	std::set<std::string> served;
	const json& serve = program.server().options.value("serve", json::object());
	for(const std::string_view name : bindingNames)
		if(serve.contains(name)) served.emplace(name);
	return served;
}

void Builder::collect(const std::function<void()>& step, const Written* about) {
	try {
		step();
	} catch(const ProgramError& error) {
		for(Finding finding : error.findings()) {
			if(finding.definition.empty() && about) finding.definition = about->name;
			findings_.push_back(std::move(finding));
		}
	} catch(const json::exception&) { // a value of another kind than its key takes, which no shape says closer
		const std::string message = "a value here isn't of the kind its key takes";
		if(about) find(*about, message);
		else findings_.push_back({true, message, "", 0, 0, ""});
	} catch(const DocumentError& error) {
		if(!about) throw;
		find(*about, error.what());
	}
}

void Builder::stopIfWrong() {
	if(std::ranges::any_of(findings_, &Finding::error)) throw ProgramError(std::move(findings_));
}

void Builder::find(const Written& at, const std::string& message, bool error) {
	findings_.push_back({error, message, at.form.file, at.form.line, at.form.column, at.name});
}

std::vector<const Written*> Builder::all(std::string_view word) const {
	std::vector<const Written*> found;
	for(const Written& one : written_)
		if(one.kind() == word) found.push_back(&one);
	return found;
}

const Written* Builder::written(std::string_view word, std::string_view name) const {
	const auto found =
	    std::ranges::find_if(written_, [&](const Written& one) { return one.kind() == word && one.name == name; });
	return found == written_.end() ? nullptr : &*found;
}

void Builder::build() {
	if(!source_.is_object() || source_.value("format", "") != infrastructureFormat)
		throw ProgramError(
		    {{true, "this isn't an infrastructure: its format isn't \"affrescoui-infrastructure\"", "", 0, 0, ""}});
	readFiles();
	stopIfWrong();
	typeTop(*top_);
	checkProvider();
	for(const Written* one : all("defresource")) collect([&] { typeResource(*one); }, one);
	for(const Written* one : all("defprocess")) collect([&] { typeProcess(*one); }, one);
	for(const Written* one : all("defentry")) collect([&] { typeEntry(*one); }, one);
	for(const Written* one : all("defrule")) collect([&] { typeRule(*one); }, one);
	for(const Written* one : all("defoutput"))
		out_.outputs_.push_back({one->name, one->about, one->options["from"], one->options["value"]});
	stopIfWrong();
	addDefaults();
	checkResources();
	check();
	stopIfWrong();
	out_.grants_ = grantsOf(out_, program_);
	writeDocument();
	out_.warnings_ = std::move(findings_);
}

void Builder::readFiles() {
	const json program = source_.value("program", json());
	if(!program.is_object() || program.empty())
		throw ProgramError({{true, "an infrastructure has a \"program\"", "", 0, 0, ""}});
	std::vector<Form> definitions;
	for(const auto& [file, texts] : program.items()) {
		if(!texts.is_object()) throw ProgramError({{true, "expected definitions, by name", file, 0, 0, ""}});
		collect([&] { readFile(file, texts, definitions); });
	}
	if(definitions.size() > SourceLimits::definitions)
		throw ProgramError({{true, "an infrastructure has at most 4096 definitions", "", 0, 0, ""}});
	// Values first: a definition of one file may name a `def` of another
	std::erase_if(definitions, [&](const Form& form) { return isShared(form); });
	written_.reserve(definitions.size()); // top_ points into it
	for(const Form& form : definitions) collect([&] { readDefinition(form); });
	if(!top_ && findings_.empty())
		throw ProgramError({{true, "an infrastructure has one definfrastructure", program.begin().key(), 0, 0, ""}});
}

void Builder::readFile(const std::string& file, const json& texts, std::vector<Form>& definitions) {
	std::string text; // the file again, one blank line between two definitions
	for(const auto& [name, definition] : texts.items()) {
		if(!definition.is_string() || definition.get_ref<const std::string&>().size() > SourceLimits::fileBytes)
			throw ProgramError({{true, "a definition is its text, of at most 1 MiB", file, 0, 0, name}});
		if(!net::isUtf8(definition.get_ref<const std::string&>()))
			throw ProgramError({{true, "it holds bytes that aren't UTF-8", file, 0, 0, name}});
		text += (text.empty() ? "" : "\n\n") + definition.get_ref<const std::string&>();
	}
	for(Form& form : server::formsOfFile(text, file)) definitions.push_back(std::move(form));
}

bool Builder::isShared(const Form& form) {
	const std::vector<Form> items = form.starts('(') ? server::inside(form) : std::vector<Form>{};
	if(!items.empty() && items.front().text == "ns") return true;
	if(items.size() < 3 || items.front().text != "def") return false;
	if(!defs_.emplace(items[1].text, items.back()).second)
		findings_.push_back({true, "it is defined twice", form.file, form.line, form.column, items[1].text});
	return true;
}

void Builder::readDefinition(const Form& form) {
	const std::vector<Form> items = form.starts('(') ? server::inside(form) : std::vector<Form>{};
	if(items.size() < 2) failAt(form, "", "an infrastructure's file holds definitions only");
	const WordSpec* word = wordOf(items.front().text);
	if(!word) failAt(form, items[1].text, "\"" + items.front().text + "\" isn't a word of an infrastructure");
	Written one{word, items[1].text, "", form, json::object()};
	if(!data::isName(one.name)) failAt(items[1], one.name, "a name is letters and digits, starting with a letter");
	const std::optional<std::string> about = items.size() > 2 ? literalOf(items[2]) : std::nullopt;
	if(!about || about->empty())
		failAt(form, one.name, "every definition has a sentence after its name, saying what it is for");
	one.about = *about;
	if(written(one.kind(), one.name)) failAt(form, one.name, "it is defined twice");
	if(one.kind() == "defoutput") {
		if(items.size() != 4) failAt(form, one.name, "an output is one value: front.address");
		readOutput(one, items[3]);
	} else {
		readKeys(one, items);
	}
	const bool isTop = one.kind() == "definfrastructure";
	if(isTop && top_) failAt(form, one.name, "an infrastructure has one definfrastructure");
	written_.push_back(std::move(one));
	if(isTop) top_ = &written_.back();
}

void Builder::readOutput(Written& written, const Form& value) {
	const std::size_t dot = value.text.find('.');
	if(!value.isWord() || dot == std::string::npos || dot == 0 || dot + 1 == value.text.size())
		failAt(value, written.name, "an output names something of an entry or a resource: front.address");
	written.options = {{"from", value.text.substr(0, dot)}, {"value", value.text.substr(dot + 1)}};
}

void Builder::readKeys(Written& written, const std::vector<Form>& items) {
	std::size_t from = 3;
	const std::vector<server::Pair> pairs = server::pairsOf(items, from, written.name);
	if(from != items.size()) failAt(items[from], written.name, "expected a keyword and its value here");
	for(const server::Pair& pair : pairs) {
		const auto key = std::ranges::find(written.word->keys, pair.name, &KeySpec::name);
		if(key == written.word->keys.end())
			failAt(pair.key, written.name, "\"" + items.front().text + "\" has no key " + pair.key.text);
		collect([&] { readKey(written, *key, pair.value); }, &written);
	}
	for(const KeySpec& key : written.word->keys)
		if(key.required && !std::ranges::contains(pairs, key.name, &server::Pair::name))
			failAt(written.form, written.name, "it needs :" + std::string(key.name));
}

void Builder::readKey(Written& written, const KeySpec& key, const Form& value) {
	json read;
	bool right = false;
	if(key.shape == Shape::Test) {
		read = testOf(value);
		right = decides(read);
	} else if(key.shape == Shape::Name) {
		read = value.text;
		right = value.isWord();
	} else {
		read = valueOf(value);
		if(key.shape == Shape::Names && read.is_string()) read = json::array({read});
		right = fits(read, key.shape);
	}
	if(!right) failAt(value, written.name, ":" + std::string(key.name) + " is " + std::string(expected(key.shape)));
	written.options[key.name] = std::move(read);
}

void Builder::typeTop(const Written& written) {
	out_.name_ = written.name;
	out_.about_ = written.about;
	out_.provider_ = written.options.value("provider", "");
	out_.objectives_ = written.options.value("objectives", std::vector<std::string>());
	collect([&] { typeRollout(written); }, &written);
}

void Builder::typeRollout(const Written& top) {
	const json said = top.options.value("rollout", json());
	if(said.is_null()) return;
	Rollout rollout;
	rollout.steps = said.at("steps").get<std::vector<int>>();
	rollout.holdMs = timeIn(said, "hold", 0);
	rollout.keep = said.value("keep", std::vector<std::string>());
	const bool rises = std::ranges::adjacent_find(rollout.steps, std::ranges::greater_equal()) == rollout.steps.end();
	if(rollout.steps.empty() || !rises || rollout.steps.front() < 1 || rollout.steps.back() != 100)
		find(top, ":rollout :steps are shares that grow to 100: [5 25 100]");
	if(rollout.holdMs == 0) find(top, ":rollout needs :hold, how long each step lasts: \"10m\"");
	out_.rollout_ = std::move(rollout);
}

void Builder::typeResource(const Written& written) {
	Resource resource;
	resource.name = written.name;
	resource.about = written.about;
	resource.is = written.options["is"];
	resource.product = resource.is["type"];
	resource.existing = written.options.value("existing", false);
	resource.sample = written.options.value("sample", 1.0);
	resource.keepMs = timeIn(written.options, "keep", 0);
	if(const server::Definition* asked = program_.find("defresource", written.name)) {
		resource.kind = asked->options.value("is", "");
		resource.asks = asked->options;
		resource.asks.erase("is");
	} else if(written.name == "telemetry") {
		resource.kind = "telemetry";
	}
	out_.resources_.push_back(std::move(resource));
}

void Builder::typeProcess(const Written& written) {
	Process process;
	process.name = written.name;
	process.about = written.about;
	const json count = written.options.value("count", json(1));
	const json range = count.is_array() ? count : json::array({count, count});
	if(range.size() != 2 || !range[0].is_number_integer() || !range[1].is_number_integer() || range[0] < 1 ||
	   range[1] < range[0] || range[1] > mostProcesses)
		return find(written, ":count is a number from 1 to 1000, or the fewest and the most: [2 12]");
	process.least = range[0];
	process.most = range[1];
	typeRuns(written, process);
	typeGrowth(written, process);
	out_.processes_.push_back(std::move(process));
}

void Builder::typeRuns(const Written& written, Process& process) {
	const auto names = [&](std::string_view kind) {
		std::vector<std::string> all;
		for(const server::Definition* one : program_.all(kind)) all.push_back(one->name);
		return all;
	};
	const auto add = [](std::vector<std::string>& to, const std::vector<std::string>& more) {
		for(const std::string& one : more)
			if(!std::ranges::contains(to, one)) to.push_back(one);
	};
	const std::set<std::string> served = bindingsOf(program_);
	for(const std::string& name : written.options["runs"].get<std::vector<std::string>>()) {
		if(name == "web") process.bindings.insert(served.begin(), served.end());
		else if(name == "workers") {
			add(process.workers, names("defworker"));
			add(process.workflows, names("defworkflow"));
		} else if(name == "jobs") add(process.jobs, names("defjob"));
		else if(served.contains(name)) process.bindings.insert(name);
		else if(std::ranges::contains(bindingNames, std::string_view(name)))
			find(written, "it runs " + name + ", which the server doesn't serve", false);
		else if(program_.find("defworker", name)) add(process.workers, {name});
		else if(program_.find("defworkflow", name)) add(process.workflows, {name});
		else if(program_.find("defjob", name)) add(process.jobs, {name});
		else find(written, "it runs " + name + ", which is no binding, worker, workflow or job of the server");
	}
}

void Builder::typeGrowth(const Written& written, Process& process) {
	const json grow = written.options.value("grow", json());
	if(grow.is_null()) return;
	const json& on = grow.at("on");
	const bool waiting = on.is_object() && on.value("type", "") == "waiting" && on.contains("value");
	if(waiting) process.growsOn = "waiting " + on["value"].get<std::string>();
	else if(on == "connections") process.growsOn = "connections";
	else find(written, ":grow :on is connections, or what waits in a queue: (waiting tickets)");
	if(waiting) checkTest(written, json::array({"waiting", {{"read", on["value"]}}}));
	const json per = grow.value("per", json(0));
	if(!per.is_number_integer() || per < 1) find(written, ":grow needs :per, how many of them one process serves");
	else process.growsPer = per;
	if(process.least == process.most) find(written, "it has :grow, and :count leaves it no room: [2 12]");
}

void Builder::typeEntry(const Written& written) {
	const json& options = written.options;
	Entry entry;
	entry.name = written.name;
	entry.about = written.about;
	entry.listen = options.value("listen", "");
	entry.loopback = options.value("loopback", false);
	entry.behindProxy = options.value("behind", "") == "proxy";
	entry.balancer = options.value("balancer", json());
	entry.host = options.value("host", "");
	entry.tls = options.value("tls", "");
	entry.health = options.value("health", "/readyz");
	entry.idleMs = timeIn(options, "idle", 0);
	entry.cutAfterMs = timeIn(options, "cutAfter", 0);
	entry.drainMs = timeIn(options, "drain", entry.drainMs);
	out_.entries_.push_back(std::move(entry));
}

void Builder::typeRule(const Written& written) {
	const json& options = written.options;
	Expectation rule;
	rule.name = written.name;
	rule.about = written.about;
	rule.on = options["on"];
	rule.overMs = timeIn(options, "over", 0);
	rule.never = options.contains("never");
	if(rule.on != "rollout" && rule.on != "server") find(written, ":on is rollout or server");
	if(rule.never == options.contains("always")) return find(written, "it needs :always or :never, one of them");
	rule.always = options[rule.never ? "never" : "always"];
	checkTest(written, rule.always);
	out_.expectations_.emplace(rule.name, std::move(rule));
}

void Builder::addDefaults() {
	if(!out_.resource("telemetry")) {
		const auto store = std::ranges::find(out_.resources_, "store", &Resource::kind);
		Resource telemetry;
		telemetry.name = telemetry.kind = "telemetry";
		telemetry.about = "Kept in the store for a day, and sent nowhere.";
		telemetry.is = store == out_.resources_.end() || store->product == "memory"
		                   ? json{{"type", "memory"}}
		                   : json{{"type", "table"}, {"in", store->name}};
		telemetry.product = telemetry.is["type"];
		telemetry.keepMs = dayMs;
		out_.resources_.push_back(std::move(telemetry));
	}
	// In the server's order, telemetry last: the same document however the files are ordered
	const std::vector<const server::Definition*> asked = program_.all("defresource");
	const auto place = [&](const Resource& one) {
		return std::ranges::find(asked, one.name, [](const auto* resource) { return resource->name; }) - asked.begin();
	};
	std::ranges::stable_sort(out_.resources_, std::ranges::less(), place);
	if(all("defprocess").empty()) {
		Process process;
		process.name = "all";
		process.about = "Everything in one process.";
		process.bindings = bindingsOf(program_);
		for(const server::Definition* one : program_.all("defworker")) process.workers.push_back(one->name);
		for(const server::Definition* one : program_.all("defworkflow")) process.workflows.push_back(one->name);
		for(const server::Definition* one : program_.all("defjob")) process.jobs.push_back(one->name);
		out_.processes_.push_back(std::move(process));
	}
	const bool own = out_.provider_.empty() && std::ranges::all_of(out_.entries_, [](const Entry& entry) {
		                 return entry.loopback || isOwnAddress(entry.listen);
	                 });
	out_.changes_ = top_->options.value("changes", own ? "live" : "frozen");
}

void Builder::writeDocument() {
	json& document = out_.document_ = {
	    {"format", infrastructureFormat}, {"version", 1}, {"name", out_.name_}, {"about", out_.about_}};
	document.update(top_->options);
	document["changes"] = out_.changes_;
	json& limits = document["limits"];
	if(limits.is_null()) limits = json::object();
	if(!limits.contains("delete")) limits["delete"] = {{"after", deleteAfter}};
	for(const char* section : {"resources", "processes", "entries", "outputs", "rules"})
		document[section] = json::object();
	for(const Written& one : written_) {
		if(&one == top_) continue;
		json value = {{"about", one.about}};
		value.update(one.options);
		document[one.word->form->section][one.name] = std::move(value);
	}
	if(!document["resources"].contains("telemetry")) {
		const Resource& telemetry = *out_.resource("telemetry");
		document["resources"]["telemetry"] = {{"about", telemetry.about}, {"is", telemetry.is}, {"keep", "1d"}};
	}
	if(document["processes"].empty()) {
		const Process& all = out_.processes_.front();
		document["processes"][all.name] = {
		    {"about", all.about}, {"runs", json::array({"web", "workers", "jobs"})}, {"count", 1}};
	}
	document["program"] = source_["program"];
}

} // namespace affresco::infrastructure
