/// @file
/// Fuzzes what a stranger can send to a device server, and what one can send to a device
/// (modules/shared/net/src/devices): the first bytes of a connection, the messages of the opening, sealed records and
/// page addresses.
///
/// The first byte picks what is read. The random numbers of an opening are fixed here, so an input gives the same run
/// each time. A request that is taken names a plain path; nobody without the secret gets through an opening, and no
/// changed byte does; no record opens but the one that was sealed; a secret has one text.

#include "../../modules/shared/net/src/devices/DeviceAddress.hpp" // by path: clang-tidy reads this without include folders
#include "../../modules/shared/net/src/devices/DeviceKeys.hpp"
#include "../../modules/shared/net/src/devices/DeviceProtocol.hpp"
#include "../../modules/shared/net/src/devices/DeviceSite.hpp"
#include "../../modules/shared/net/src/websocket/WebSocketFrames.hpp"
#include "Fuzz.hpp"

#include <affresco/net/DeviceLink.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace {

namespace device = affresco::net::device;

/// A secret made of one byte.
/// @param byte The byte.
/// @return It.
device::Secret secretOf(std::uint8_t byte) {
	device::Secret secret;
	secret.bytes().fill(byte);
	return secret;
}

/// What both ends keep of the code of an opening between two ends that have it.
/// @return It.
const device::Credential& credential() {
	static const device::Credential kept = device::credentialOf(device::SecretKind::Code, secretOf(1));
	return kept;
}

/// What an end keeps of the code a stranger doesn't have. Another one than credential(): libFuzzer watches what the
/// program compares, so it learns the messages of the openings run here, and would send them back.
/// @return It.
const device::Credential& unknownCredential() {
	static const device::Credential kept = device::credentialOf(device::SecretKind::Code, secretOf(7));
	return kept;
}

/// The device's random numbers of these runs.
/// @return They.
const device::Fresh& deviceFresh() {
	static const device::Fresh kept{.nonce = secretOf(2), .ephemeral = secretOf(3)};
	return kept;
}

/// The server's random numbers of these runs.
/// @return They.
const device::Fresh& serverFresh() {
	static const device::Fresh kept{.nonce = secretOf(4), .ephemeral = secretOf(5)};
	return kept;
}

/// Reads a connection's first bytes as a request.
/// @param bytes The bytes.
void checkRequest(std::string_view bytes) {
	const device::DeviceRequest request = device::parseDeviceRequest(bytes.substr(0, device::maxRequestBytes + 1));
	constexpr std::array statuses{0, 400, 405, 431};
	if(std::ranges::find(statuses, request.status) == statuses.end()) affresco::fuzz::broken("a known status");
	if(request.status != 0) {
		static_cast<void>(device::deviceRefusal(request.status));
		return;
	}
	if(request.method != "GET" && request.method != "HEAD") affresco::fuzz::broken("a request only reads");
	if(!request.path.starts_with('/') || request.path.find_first_of("? \r\n") != std::string::npos)
		affresco::fuzz::broken("a path is one word without its query");
	if(device::deviceName(request.agent).size() > 16) affresco::fuzz::broken("a device's name is one of a few");
}

/// Sends bytes nobody with the secret made to both ends of an opening.
/// @param bytes The bytes.
void checkStranger(std::string_view bytes) {
	if(device::parseHello(bytes)) {
		device::ServerOpening server(unknownCredential(), bytes, serverFresh());
		if(server.finish(bytes)) affresco::fuzz::broken("a stranger's proof is refused");
	}
	device::DeviceOpening own(unknownCredential(), deviceFresh());
	device::LinkKeys keys;
	if(own.answer(bytes, keys)) affresco::fuzz::broken("a stranger's challenge is refused");
	device::ServerOpening server(unknownCredential(), device::DeviceOpening(unknownCredential(), deviceFresh()).hello(),
	                             serverFresh());
	if(server.finish(bytes)) affresco::fuzz::broken("a stranger's proof is refused");
}

/// Changes a message.
/// @param message The message.
/// @param change The bytes to add to its own by XOR, from its start; those past its end follow it.
/// @return Whether it changed.
bool alter(std::string& message, std::string_view change) {
	const std::string before = message;
	for(std::size_t i = 0; i < change.size(); ++i) {
		if(i < message.size()) message[i] = static_cast<char>(message[i] ^ change[i]);
		else message += change[i];
	}
	return message != before;
}

/// Runs an opening between two ends that have the secret, one of its messages changed on the way.
/// @param bytes Which message, then the change.
void checkAltered(std::string_view bytes) {
	if(bytes.empty()) return;
	const int which = static_cast<std::uint8_t>(bytes[0]) % 3;
	const std::string_view change = bytes.substr(1);
	device::DeviceOpening own(credential(), deviceFresh());
	std::string hello = own.hello();
	bool changed = which == 0 && alter(hello, change);
	device::ServerOpening server(credential(), hello, serverFresh());
	std::string challenge = server.challenge();
	changed = (which == 1 && alter(challenge, change)) || changed;
	device::LinkKeys keys;
	auto proof = own.answer(challenge, keys);
	if(changed && proof) affresco::fuzz::broken("a changed opening fails at the device");
	if(!changed && !proof) affresco::fuzz::broken("an opening that nobody changed goes on");
	if(!proof) return;
	changed = which == 2 && alter(*proof, change);
	const auto theirs = server.finish(*proof);
	if(changed == theirs.has_value()) affresco::fuzz::broken("a proof is taken if and only if nobody changed it");
	if(theirs && !(theirs->toDevice.same(keys.toDevice) && theirs->toServer.same(keys.toServer)))
		affresco::fuzz::broken("both ends have the same keys");
}

/// Opens records: any bytes, then a sealed one changed on the way.
/// @param bytes The bytes.
void checkRecords(std::string_view bytes) {
	// Not the key that seals below, for the reason unknownCredential() gives
	if(device::Opener(secretOf(8)).open(bytes)) affresco::fuzz::broken("no record opens that wasn't sealed");
	const std::string_view data = bytes.substr(0, device::maxRecordBytes);
	std::string sealed = device::Sealer(secretOf(6)).seal(device::RecordKind::Last, data);
	device::Opener opener(secretOf(6));
	const auto record = opener.open(sealed);
	if(!record || record->data != data) affresco::fuzz::broken("a sealed record opens as it was");
	if(opener.open(sealed)) affresco::fuzz::broken("a record opens once");
	if(alter(sealed, bytes) && device::Opener(secretOf(6)).open(sealed))
		affresco::fuzz::broken("a changed record doesn't open");
	device::MessageParts parts(1024);
	if(parts.add(*record) == device::MessageParts::Added::Whole && parts.take() != data)
		affresco::fuzz::broken("a message is what was sent");
}

/// Reads a page's address, a link as a person pastes it, and a secret's text.
/// @param bytes The text.
void checkAddress(std::string_view bytes) {
	const auto url = device::parseDeviceUrl(bytes);
	if(url && !device::isPrivateAddress(url->address) && !device::isLoopbackAddress(url->address))
		affresco::fuzz::broken("a page's address is on the local network");
	const affresco::net::DeviceLinkText link = affresco::net::readDeviceLink(bytes);
	if((link.problem == affresco::net::LinkProblem::None) == link.url.empty())
		affresco::fuzz::broken("a link is read, or refused for a reason");
	if(!link.url.empty()) {
		const auto read = device::parseDeviceUrl(link.url);
		if(!read || !read->secret) affresco::fuzz::broken("a link that is read opens");
		if(affresco::net::readDeviceLink(link.url).url != link.url) affresco::fuzz::broken("a link read is a link");
	}
	const auto secret = device::Secret::parse(bytes);
	if(secret && secret->text() != bytes) affresco::fuzz::broken("a secret has one text");
}

/// Reads frames as the server does before a device proved anything.
/// @param bytes The frames.
void checkFrames(std::string_view bytes) {
	using affresco::net::FrameEvent;
	affresco::net::FrameReader frames(true, device::maxOpeningBytes, affresco::net::Opcode::Binary);
	frames.feed(bytes);
	while(const auto event = frames.next()) {
		if(event->kind == FrameEvent::Kind::Message && event->data.size() > device::maxOpeningBytes)
			affresco::fuzz::broken("a message is within the limit");
		if(event->kind == FrameEvent::Kind::Error) return;
	}
}

} // namespace

/// libFuzzer's entry point.
/// @param data The input.
/// @param size Its size.
/// @return 0.
extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
	if(size == 0) return 0;
	const auto bytes = affresco::fuzz::text(data + 1, size - 1);
	switch(data[0] % 6) {
	case 0:
		checkRequest(bytes);
		break;
	case 1:
		checkStranger(bytes);
		break;
	case 2:
		checkAltered(bytes);
		break;
	case 3:
		checkRecords(bytes);
		break;
	case 4:
		checkAddress(bytes);
		break;
	default:
		checkFrames(bytes);
		break;
	}
	return 0;
}
