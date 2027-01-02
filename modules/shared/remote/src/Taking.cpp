/// @file
/// A client's connection to a server that changed: the contract it gives now is asked for, and gone on with.

#include "affresco/remote/Connection.hpp"

#include <utility>

namespace affresco::remote {

void Connection::seek(const std::string& commit) {
	if(!told_.contract || commit.empty() || commit == sought_) return; // asked once, so two that disagree don't go on
	sought_ = commit;
	seeking_ = next_++;
	json message = {{"type", "contract"}, {"id", seeking_}};
	if(!options_.role.empty()) message["role"] = options_.role;
	say(messageText(message));
	options_.later(options_.answerWithin, [this, id = seeking_, alive = std::weak_ptr<bool>(alive_)] {
		if(alive.lock() && id == seeking_) sought();
	});
}

void Connection::offered(const Offer& offer) {
	if(!offer.id) { // a notice: whoever has several roles hears of each one's
		if(!offer.role.empty() && !options_.role.empty() && offer.role != options_.role) return;
		contract_ = offer.commit;
		if(ready_ && contract_ != options_.contract) seek(contract_);
		return;
	}
	if(seeking_ == 0 || *offer.id != seeking_) return; // nobody asked, or something newer was asked since
	const auto alive = std::weak_ptr<bool>(alive_);
	if(told_.contract) told_.contract(offer.contract, !held_);
	if(alive.lock()) sought();
}

void Connection::sought() {
	seeking_ = 0;
	if(!std::exchange(held_, false)) return;
	for(auto& [id, watch] : watches_) watch.version.reset(); // the last answers stay, and may have another form
	kept_.clear();
	begin();
}

void Connection::take(std::string commit) {
	if(commit.empty() || commit == options_.contract) return;
	options_.contract = std::move(commit);
	kept_.clear(); // in the form of the contract before
	if(!ready_) {
		for(auto& [id, watch] : watches_) watch.version.reset(); // so they are asked whole
		return;
	}
	if(options_.uses) uses_ = options_.uses();
	Hello hello;
	hello.contract = options_.contract;
	hello.uses = options_.uses ? uses_.hash() : std::string();
	say(helloText(hello));
	if(held_) return sought();
	again_.clear();
	for(auto& [id, watch] : watches_) {
		if(watch.topic) continue; // what a topic says isn't the models'
		watch.again = !asked_.contains(id);
		again_.push_back(id);
	}
	refresh();
	settle();
}

void Connection::refresh() {
	while(ready_ && !held_ && !again_.empty() && asked_.size() < Limits::sent) {
		const std::uint64_t id = again_.front();
		again_.pop_front();
		const auto watch = watches_.find(id);
		if(watch == watches_.end()) continue;
		say(messageText({{"type", "unwatch"}, {"id", id}}));
		watch->second.version.reset();
		ask(id, watch->second);
	}
}

} // namespace affresco::remote
