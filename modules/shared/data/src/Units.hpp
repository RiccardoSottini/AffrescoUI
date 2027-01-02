#pragma once

/// @file
/// What data::Unit and the delivery of its messages share: their tables, and how a message is written.

#include "affresco/data/Unit.hpp"
#include "StoreImpl.hpp"

namespace affresco::data {

/// How they reach a store's implementation.
struct UnitAccess {
	/// The implementation, with the tables of units. @param store The store. @return It.
	static Store::Impl& of(Store& store);
	/// Tells a store's listeners what a unit wrote, once it is kept. @param store The store.
	static void tell(Store& store);
};

/// Writes a message, inside a transaction. One of a queue that drops repeats isn't written if the same body was, less
/// than its `dedupe` ago. @param impl The store. @param message It.
void leaveMessage(Store::Impl& impl, const Message& message);

} // namespace affresco::data
