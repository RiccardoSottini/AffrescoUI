/// @file
/// The language's values (Value.hpp) and the heap that owns what they point at (Objects.hpp).

#include "machine/Objects.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>

#ifdef __SANITIZE_ADDRESS__
#define AFFRESCOUI_LISP_ASAN 1
#endif
#ifdef __has_feature
#if __has_feature(address_sanitizer)
#define AFFRESCOUI_LISP_ASAN 1
#endif
#endif
#ifdef AFFRESCOUI_LISP_ASAN
#include <sanitizer/asan_interface.h>
#endif

namespace affresco::lisp {

namespace {

/// A sequence's object. @param value The list or the vector, not a view. @return It.
const SequenceObject& sequenceOf(const Value& value) { return *static_cast<const SequenceObject*>(value.pointer()); }

/// A map's object. @param value The map, not a view. @return It.
const MapObject& mapOf(const Value& value) { return *static_cast<const MapObject*>(value.pointer()); }

/// The member of a JSON object at an index.
/// @param object The object.
/// @param index The index.
/// @return The member.
const auto& memberOf(const json& object, std::size_t index) {
	return *std::next(object.get_ref<const json::object_t&>().begin(), static_cast<std::ptrdiff_t>(index));
}

} // namespace

Value Value::boolean(bool value) noexcept {
	Value made;
	made.kind_ = Kind::Boolean;
	made.bits_.boolean = value;
	return made;
}

Value Value::integer(std::int64_t value) noexcept {
	Value made;
	made.kind_ = Kind::Integer;
	made.bits_.integer = value;
	return made;
}

Value Value::real(double value) noexcept {
	Value made;
	made.kind_ = Kind::Float;
	made.bits_.real = value;
	return made;
}

Value Value::view(const json& value) {
	Value made;
	switch(value.type()) {
	case json::value_t::boolean:
		return boolean(value.get_ref<const json::boolean_t&>());
	case json::value_t::number_integer:
		return integer(value.get_ref<const json::number_integer_t&>());
	case json::value_t::number_unsigned: { // JSON text's positive integers: Unsigned only above what Integer holds
		const std::uint64_t natural = value.get_ref<const json::number_unsigned_t&>();
		if(natural <= static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
			return integer(static_cast<std::int64_t>(natural));
		made.kind_ = Kind::Unsigned;
		made.bits_.natural = natural;
		return made;
	}
	case json::value_t::number_float:
		return real(value.get_ref<const json::number_float_t&>());
	case json::value_t::string:
		made.kind_ = Kind::String;
		break;
	case json::value_t::array:
		made.kind_ = Kind::Vector;
		break;
	case json::value_t::object:
		made.kind_ = Kind::Map;
		break;
	default:
		return made; // null, and what JSON text never holds
	}
	made.view_ = true;
	made.bits_.viewed = &value;
	return made;
}

Value Value::object(Kind kind, const void* object) noexcept {
	Value made;
	made.kind_ = kind;
	made.bits_.pointer = object;
	return made;
}

double Value::asDouble() const noexcept {
	switch(kind_) {
	case Kind::Integer:
		return static_cast<double>(bits_.integer);
	case Kind::Unsigned:
		return static_cast<double>(bits_.natural);
	case Kind::Float:
		return bits_.real;
	default:
		return 0;
	}
}

json Value::numberAsJson() const {
	if(kind_ == Kind::Integer) return bits_.integer;
	if(kind_ == Kind::Unsigned) return bits_.natural;
	return bits_.real;
}

std::string_view Value::text() const {
	if(kind_ != Kind::String && kind_ != Kind::Symbol && kind_ != Kind::Keyword) return {};
	if(view_) return bits_.viewed->get_ref<const std::string&>();
	return static_cast<const TextObject*>(bits_.pointer)->text;
}

std::size_t Value::count() const noexcept {
	if(kind_ == Kind::Set) return setObjectOf(*this).size;
	if(kind_ != Kind::List && kind_ != Kind::Vector && kind_ != Kind::Map) return 0;
	if(view_) return bits_.viewed->size();
	return kind_ == Kind::Map ? mapOf(*this).entries.size() : sequenceOf(*this).size;
}

Value Value::at(std::size_t index) const {
	const auto item = [&] {
		if(view_) return view((*bits_.viewed)[index]);
		if(kind_ == Kind::Set) return setObjectOf(*this).storage->items->values[index];
		const SequenceObject& sequence = sequenceOf(*this);
		return sequence.items->values[sequence.offset + index];
	};
	return mark_ == Mark::Whole ? item().withMark(true) : item();
}

std::string_view Value::keyAt(std::size_t index) const {
	return view_ ? std::string_view(memberOf(*bits_.viewed, index).first) : mapOf(*this).entries[index].key;
}

Value Value::valueAt(std::size_t index) const {
	const Value member = view_ ? view(memberOf(*bits_.viewed, index).second) : mapOf(*this).entries[index].value;
	return mark_ == Mark::Whole ? member.withMark(true) : member;
}

Value Value::lookup(std::string_view key, bool* found) const {
	if(found) *found = false;
	if(kind_ != Kind::Map) return {};
	if(view_) {
		const auto member = bits_.viewed->find(key);
		if(member == bits_.viewed->end()) return {};
		if(found) *found = true;
		return mark_ == Mark::Whole ? view(*member).withMark(true) : view(*member);
	}
	const MapObject& map = mapOf(*this);
	const std::size_t index = map.find(key);
	if(index == map.entries.size()) return {};
	if(found) *found = true;
	return mark_ == Mark::Whole ? map.entries[index].value.withMark(true) : map.entries[index].value;
}

Place Value::place() const noexcept {
	if(view_) return {};
	switch(kind_) {
	case Kind::Symbol:
	case Kind::Keyword:
	case Kind::String:
		return static_cast<const TextObject*>(bits_.pointer)->place;
	case Kind::List:
	case Kind::Vector:
		return sequenceOf(*this).place;
	case Kind::Map:
		return mapOf(*this).place;
	case Kind::Set:
		return setObjectOf(*this).place;
	default:
		return {};
	}
}

std::string_view describeKind(const Value& value) noexcept {
	switch(value.kind()) {
	case Kind::Nil:
		return "nil";
	case Kind::Boolean:
		return "a boolean";
	case Kind::Integer:
	case Kind::Unsigned:
	case Kind::Float:
		return "a number";
	case Kind::String:
		return "a string";
	case Kind::Symbol:
		return "a symbol";
	case Kind::Keyword:
		return "a keyword";
	case Kind::List:
		return "a list";
	case Kind::Vector:
		return "a vector";
	case Kind::Map:
		return "a map";
	case Kind::Set:
		return "a set";
	default:
		return "a function";
	}
}

std::size_t MapObject::find(std::string_view key) const {
	if(entries.size() <= searched) {
		for(std::size_t index = 0; index < entries.size(); ++index)
			if(entries[index].key == key) return index;
		return entries.size();
	}
	if(!index_) {
		index_ = std::make_unique<std::map<std::string_view, std::uint32_t, std::less<>>>();
		for(std::size_t index = 0; index < entries.size(); ++index)
			index_->emplace(entries[index].key, static_cast<std::uint32_t>(index));
	}
	const auto found = index_->find(key);
	return found == index_->end() ? entries.size() : found->second;
}

namespace {

/// Marks storage no object is in, so that AddressSanitizer reports a read of a released object as it would a
/// freed one: a heap's chunks are freed only when it goes.
/// @param start Where it starts.
/// @param size Its size.
void poison([[maybe_unused]] const std::byte* start, [[maybe_unused]] std::size_t size) noexcept {
#ifdef AFFRESCOUI_LISP_ASAN
	ASAN_POISON_MEMORY_REGION(start, size);
#endif
}

/// Marks storage an object is made in (poison()).
/// @param start Where it starts.
/// @param size Its size.
void unpoison([[maybe_unused]] const std::byte* start, [[maybe_unused]] std::size_t size) noexcept {
#ifdef AFFRESCOUI_LISP_ASAN
	ASAN_UNPOISON_MEMORY_REGION(start, size);
#endif
}

} // namespace

Heap::~Heap() {
	destroy(0);
	for(const Chunk& chunk : chunks_) unpoison(chunk.bytes.get(), chunk.size); // freed as the allocator gave it
}

void Heap::release(const Mark& start) {
	if(pinned_) return;
	destroy(start.objects);
	adopted_.resize(start.adopted);
	used_ = start.chunks;
	offset_ = start.offset;
	if(chunks_.size() > used_ + 1) { // one spare is kept, for the next region
		for(std::size_t at = used_ + 1; at < chunks_.size(); ++at) unpoison(chunks_[at].bytes.get(), chunks_[at].size);
		chunks_.resize(used_ + 1);
	}
	if(used_ > 0) poison(chunks_[used_ - 1].bytes.get() + offset_, chunks_[used_ - 1].size - offset_);
	if(chunks_.size() > used_) poison(chunks_[used_].bytes.get(), chunks_[used_].size);
}

void Heap::destroy(std::size_t count) noexcept {
	while(objects_.size() > count) {
		objects_.back()->~Object();
		objects_.pop_back();
	}
}

void* Heap::allocate(std::size_t size, std::size_t alignment) {
	std::size_t at = (offset_ + alignment - 1) & ~(alignment - 1);
	if(used_ == 0 || at + size > chunks_[used_ - 1].size) {
		nextChunk(size);
		at = 0;
	}
	std::byte* const space = chunks_[used_ - 1].bytes.get() + at;
	unpoison(space, size);
	offset_ = at + size;
	return space;
}

void Heap::nextChunk(std::size_t size) {
	if(chunks_.size() > used_ && chunks_[used_].size < size) { // the spare is too small for it
		unpoison(chunks_[used_].bytes.get(), chunks_[used_].size);
		chunks_.resize(used_);
	}
	if(chunks_.size() == used_) {
		const std::size_t grown = std::min(largestChunk, firstChunk << std::min<std::size_t>(used_, 4U));
		const std::size_t chunkSize = std::max(grown, size);
		// NOLINTNEXTLINE(cppcoreguidelines-avoid-c-arrays,modernize-avoid-c-arrays): raw storage, sized at run time
		chunks_.push_back({.bytes = std::make_unique_for_overwrite<std::byte[]>(chunkSize), .size = chunkSize});
		poison(chunks_.back().bytes.get(), chunkSize);
	}
	++used_;
	offset_ = 0;
}

Value Heap::text(Kind kind, std::string_view written, Place place) {
	auto* object = make<TextObject>(written.size());
	object->text = std::string(written);
	object->place = place;
	return Value::object(kind, object);
}

Value Heap::string(std::string_view written, Place place) { return text(Kind::String, written, place); }

Value Heap::symbol(std::string_view written, Place place) { return text(Kind::Symbol, written, place); }

Value Heap::keyword(std::string_view written, Place place) { return text(Kind::Keyword, written, place); }

namespace {

/// What was made of a value, with its mark, and that of an item put in it.
/// @param made It.
/// @param from The value.
/// @param item The item, or nil.
/// @return It, marked.
Value carrying(const Value& made, const Value& from, const Value& item = {}) noexcept {
	if(from.holdsMarks()) return made.withMark(from.marked());
	return item.holdsMarks() ? made.withMark(false) : made;
}

} // namespace

bool Heap::holdMarks(std::span<const Value> items) const noexcept {
	return tracing_ && std::ranges::any_of(items, [](const Value& item) { return item.holdsMarks(); });
}

Value Heap::sequence(Kind kind, std::span<const Value> items, Place place) {
	return sequence(kind, std::vector<Value>(items.begin(), items.end()), place);
}

Value Heap::sequence(Kind kind, std::vector<Value>&& items, Place place) {
	auto* storage = make<Items>(items.size() * sizeof(Value));
	storage->values = std::move(items);
	storage->epoch = epoch_;
	auto* object = make<SequenceObject>();
	object->items = storage;
	object->size = static_cast<std::uint32_t>(storage->values.size());
	object->place = place;
	const Value made = Value::object(kind, object);
	return holdMarks(storage->values) ? made.withMark(false) : made;
}

Value Heap::part(const Value& from, std::size_t offset, std::size_t size) {
	if(from.isView()) {
		std::vector<Value> items;
		charge(size * sizeof(Value));
		items.reserve(size);
		for(std::size_t index = 0; index < size; ++index) items.push_back(from.at(offset + index));
		return carrying(sequence(from.kind(), std::move(items)), from);
	}
	const SequenceObject& whole = sequenceOf(from);
	auto* object = make<SequenceObject>();
	object->items = whole.items;
	object->offset = whole.offset + static_cast<std::uint32_t>(offset);
	object->size = static_cast<std::uint32_t>(size);
	object->place = whole.place;
	return carrying(Value::object(from.kind(), object), from);
}

Value Heap::appended(const Value& from, const Value& item) {
	if(!from.isView()) {
		const SequenceObject& whole = sequenceOf(from);
		// Only values that can't see past their part share it; and a region's value goes when the region does, so it
		// isn't put in older storage, which stays
		if(whole.offset + whole.size == whole.items->values.size() && whole.items->epoch == epoch_) {
			charge(sizeof(Value));
			const_cast<Items*>(whole.items)->values.push_back(item); // NOLINT(cppcoreguidelines-pro-type-const-cast)
			auto* object = make<SequenceObject>();
			object->items = whole.items;
			object->offset = whole.offset;
			object->size = whole.size + 1;
			object->place = whole.place;
			return carrying(Value::object(from.kind(), object), from, item);
		}
	}
	std::vector<Value> items;
	charge((from.count() + 1) * sizeof(Value));
	items.reserve(from.count() + 1);
	for(std::size_t index = 0; index < from.count(); ++index) items.push_back(from.at(index));
	items.push_back(item);
	return carrying(sequence(from.kind(), std::move(items)), from);
}

Value Heap::keyOf(const Value& from, std::size_t index) {
	const Value key = string(from.keyAt(index));
	return from.holdsMarks() ? key.withMark(true) : key;
}

Value Heap::map(std::vector<MapEntry>&& entries, Place place) {
	auto* object = make<MapObject>(entries.size() * sizeof(MapEntry));
	object->entries = std::move(entries);
	object->place = place;
	const Value made = Value::object(Kind::Map, object);
	const bool holds = tracing_ && std::ranges::any_of(object->entries,
	                                                   [](const MapEntry& entry) { return entry.value.holdsMarks(); });
	return holds ? made.withMark(false) : made;
}

Value Heap::set(std::vector<Value>&& members, std::span<const std::size_t> hashes, Place place) {
	charge(members.size() * setIndexCost);
	auto* storage = make<SetStorage>();
	storage->hashes.assign(hashes.begin(), hashes.end());
	storage->index.reserve(members.size());
	for(std::size_t position = 0; position < hashes.size(); ++position)
		storage->index.emplace(hashes[position], static_cast<std::uint32_t>(position));
	const Value items = sequence(Kind::Vector, std::move(members));
	storage->items = const_cast<Items*>(sequenceOf(items).items); // NOLINT(cppcoreguidelines-pro-type-const-cast)
	auto* object = make<SetObject>();
	object->storage = storage;
	object->size = static_cast<std::uint32_t>(hashes.size());
	object->place = place;
	return carrying(Value::object(Kind::Set, object), items);
}

Value Heap::setAppended(const Value& from, const Value& item, std::size_t hash) {
	const SetObject& whole = setObjectOf(from);
	// As appended(): only a set that ends its storage, made in this region, adds to it; a vector over the same Items
	// (setItems()) that grew it leaves it longer than any set, so that no set takes that item for a member
	if(whole.size == whole.storage->items->values.size() && whole.storage->items->epoch == epoch_) {
		charge(sizeof(Value) + setIndexCost);
		auto* storage = const_cast<SetStorage*>(whole.storage); // NOLINT(cppcoreguidelines-pro-type-const-cast)
		storage->items->values.push_back(item);
		storage->hashes.push_back(hash);
		storage->index.emplace(hash, whole.size);
		auto* object = make<SetObject>();
		object->storage = storage;
		object->size = whole.size + 1;
		object->place = whole.place;
		return carrying(Value::object(Kind::Set, object), from, item);
	}
	const auto end = static_cast<std::ptrdiff_t>(whole.size);
	charge((whole.size + 1) * (sizeof(Value) + sizeof(std::size_t)));
	std::vector<Value> members(whole.storage->items->values.begin(), whole.storage->items->values.begin() + end);
	std::vector<std::size_t> hashes(whole.storage->hashes.begin(), whole.storage->hashes.begin() + end);
	members.push_back(item);
	hashes.push_back(hash);
	return carrying(set(std::move(members), hashes, whole.place), from, item);
}

Value Heap::setItems(const Value& from) {
	const SetObject& whole = setObjectOf(from);
	auto* object = make<SequenceObject>();
	object->items = whole.storage->items;
	object->size = whole.size;
	return carrying(Value::object(Kind::Vector, object), from);
}

std::string_view Heap::keep(std::string_view written) {
	auto* object = make<TextObject>(written.size());
	object->text = std::string(written);
	return object->text;
}

const std::string* Heap::file(const std::string& name) {
	for(const std::string& kept : files_)
		if(kept == name) return &kept;
	return &files_.emplace_back(name);
}

std::string_view keyText(const Value& key) {
	if(key.kind() != Kind::String && key.kind() != Kind::Keyword)
		throw Problem("a map's key is a keyword or a string, not " + std::string(describeKind(key)));
	return key.text();
}

std::optional<std::int64_t> wholeNumber(const Value& value) noexcept {
	constexpr double exact = 9007199254740992.0; // 2^53
	switch(value.kind()) {
	case Kind::Integer:
		return value.asInteger();
	case Kind::Unsigned:
		if(value.asUnsigned() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))
			return std::nullopt;
		return static_cast<std::int64_t>(value.asUnsigned());
	case Kind::Float: {
		const double real = value.asDouble();
		if(!std::isfinite(real) || std::trunc(real) != real || std::abs(real) > exact) return std::nullopt;
		return static_cast<std::int64_t>(real);
	}
	default:
		return std::nullopt;
	}
}

} // namespace affresco::lisp
