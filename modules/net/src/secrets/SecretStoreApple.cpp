/// @file
/// @brief systemSecretStore on macOS: the Keychain's generic passwords (Security framework).

#include "affresco/net/SignIn.hpp"

#include <CoreFoundation/CoreFoundation.h>
#include <Security/Security.h>

#include <memory>

namespace affresco::net {

namespace {

/// @brief Releases a Core Foundation object.
struct Release {
	/// @brief Releases it.
	/// @param object The object, or null.
	void operator()(const void* object) const noexcept {
		if(object) CFRelease(object);
	}
};

/// @brief A Core Foundation object, released when it goes.
template<typename Type> using Owned = std::unique_ptr<std::remove_pointer_t<Type>, Release>;

/// @brief A CFString of UTF-8 text.
/// @param text The text.
/// @return It, or null when it isn't UTF-8 (or there is no memory).
Owned<CFStringRef> text(const std::string& text) {
	return Owned<CFStringRef>(CFStringCreateWithBytes(nullptr, reinterpret_cast<const UInt8*>(text.data()),
	                                                  static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false));
}

/// @brief The Keychain's generic passwords, under one service.
class KeychainSecretStore final : public SecretStore {
public:
	/// @brief Keeps the service.
	/// @param service The service.
	explicit KeychainSecretStore(std::string service) : service_(std::move(service)) {}

	/// @brief Reads a secret (see SecretStore::read). @param key Its key.
	/// @return It, or nullopt if there is none (or the store can't be read).
	[[nodiscard]] std::optional<std::string> read(const std::string& key) override {
		const auto query = base(key);
		if(!query) return std::nullopt;
		CFDictionarySetValue(query.get(), kSecReturnData, kCFBooleanTrue);
		CFDictionarySetValue(query.get(), kSecMatchLimit, kSecMatchLimitOne);
		CFTypeRef found = nullptr;
		if(SecItemCopyMatching(query.get(), &found) != errSecSuccess || !found) return std::nullopt;
		const Owned<CFDataRef> data(static_cast<CFDataRef>(found));
		return std::string(reinterpret_cast<const char*>(CFDataGetBytePtr(data.get())),
		                   static_cast<std::size_t>(CFDataGetLength(data.get())));
	}

	/// @brief Keeps a secret, replacing the one under the same key (see SecretStore::write). @param key Its key.
	/// @param secret The secret. @return Whether it was kept.
	bool write(const std::string& key, const std::string& secret) override {
		const Owned<CFDataRef> data(CFDataCreate(nullptr, reinterpret_cast<const UInt8*>(secret.data()),
		                                         static_cast<CFIndex>(secret.size())));
		const auto query = base(key);
		const auto change = Owned<CFMutableDictionaryRef>(CFDictionaryCreateMutable(
		    nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
		if(!data || !query || !change) return false;
		CFDictionarySetValue(change.get(), kSecValueData, data.get());
		if(SecItemUpdate(query.get(), change.get()) == errSecSuccess) return true;
		CFDictionarySetValue(query.get(), kSecValueData, data.get());
		CFDictionarySetValue(query.get(), kSecAttrAccessible, kSecAttrAccessibleWhenUnlockedThisDeviceOnly);
		return SecItemAdd(query.get(), nullptr) == errSecSuccess;
	}

	/// @brief Forgets a secret (see SecretStore::erase). @param key Its key.
	void erase(const std::string& key) override {
		if(const auto query = base(key)) SecItemDelete(query.get());
	}

	/// @brief The store's name for people (see SecretStore::name).
	[[nodiscard]] std::string name() const override { return "Keychain"; }

private:
	/// @brief The query of one item.
	/// @param key Its account.
	/// @return The query, or null when the service or the key isn't UTF-8 (the call then fails, and never reaches the
	/// Keychain with a missing value).
	[[nodiscard]] Owned<CFMutableDictionaryRef> base(const std::string& key) const {
		Owned<CFMutableDictionaryRef> query(
		    CFDictionaryCreateMutable(nullptr, 0, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks));
		const auto service = text(service_);
		const auto account = text(key);
		if(!query || !service || !account) return nullptr;
		CFDictionarySetValue(query.get(), kSecClass, kSecClassGenericPassword);
		CFDictionarySetValue(query.get(), kSecAttrService, service.get());
		CFDictionarySetValue(query.get(), kSecAttrAccount, account.get());
		return query;
	}

	std::string service_; ///< See the constructor.
};

} // namespace

std::shared_ptr<SecretStore> systemSecretStore(const std::string& service) {
	return std::make_shared<KeychainSecretStore>(service);
}

} // namespace affresco::net
