#pragma once

/// @file
/// SignIn: the net module's Identity. OAuth 2 and OpenID Connect sign-in for public clients: the authorization
/// code with PKCE and a loopback redirect (RFC 7636, RFC 8252), the device flow (RFC 8628), and refresh. The tokens
/// stay in this object and its SecretStore; the "auth" variable shows only states, accounts and expiry.

#include "affresco/core/Executor.hpp"
#include "affresco/core/Identity.hpp"
#include "affresco/core/Network.hpp"
#include "affresco/core/SecretStore.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace affresco::net {

class OAuthTimer;

/// How a SignIn keeps its tokens and opens the browser.
struct SignInOptions {
	/// Where refresh tokens are kept between runs: systemSecretStore() for an application, a MemorySecretStore
	/// for a test; null keeps them in memory.
	std::shared_ptr<SecretStore> store{};
	/// Opens a URL in the person's browser; empty opens the system's default one.
	std::function<void(const std::string& url)> openBrowser{};
	/// The application's name, part of each secret's key ("affrescoui/<application>/<provider>"). A host that opens
	/// apps somebody else wrote gives each its applicationAt().
	std::string application = "affrescoui";
};

/// The name that an app's sign-ins are kept under: its id and the place on this machine it was opened from. An id is
/// the app's own word, so another app that says the same one, elsewhere, has a name of its own and nobody's sign-in.
/// @param id The app's id.
/// @param place Its folder, or the file of a screen of its own; the same place however it is written, and by a link.
/// @return The id, `~` and the hash of the place.
[[nodiscard]] std::string applicationAt(const std::string& id, const std::filesystem::path& place);

/// Signs in to a document's identity providers (see Identity).
///
/// No client secret is ever used or kept: the providers are public clients. The browser flow's redirect is bound to
/// 127.0.0.1 on a port the system picks and matched exactly; the state and the nonce are random, checked in constant
/// time; every answer is bounded. A failed refresh signs out: the kept secret is erased. The token endpoints must be
/// origins the host's Network allows.
class SignIn final : public identity::Identity {
public:
	/// Takes the transport.
	/// @param executor The main thread's Executor; outlives this object.
	/// @param network The transport; outlives this object.
	/// @param options See SignInOptions.
	SignIn(Executor& executor, network::Network& network, SignInOptions options = {});
	/// Cancels every sign-in in progress (no callback runs afterwards); keeps the kept secrets.
	~SignIn() override;
	SignIn(const SignIn&) = delete;
	SignIn& operator=(const SignIn&) = delete;
	SignIn(SignIn&&) = delete;
	SignIn& operator=(SignIn&&) = delete;

	/// Declares the providers a document names; a provider that changed signs out. @param providers By name.
	void declare(const std::vector<std::pair<std::string, identity::Provider>>& providers) override;
	/// Starts signing in, or resumes a kept sign-in; returns at once. @param name The provider's name.
	/// @param done Called once on the main thread: nullopt when signed in, else an error for people.
	void signIn(const std::string& name, std::function<void(std::optional<std::string> error)> done) override;
	/// Forgets the tokens, here and in the SecretStore, and stops a sign-in in progress.
	/// @param name The provider's name.
	void signOut(const std::string& name) override;
	/// The access token to send, for the transport only: never shown or logged. @param name The provider's name.
	/// @return It, or nullopt if not signed in (or it expired).
	[[nodiscard]] std::optional<std::string> bearer(const std::string& name) const override;
	/// Takes a server's refusal of the token (401): refreshes once, else signs out.
	/// @param name The provider's name.
	void refused(const std::string& name) override;
	/// Keeps the session a server gave, in the SecretStore. @param server The server's address. @param session It; ""
	/// to forget it.
	void keep(const std::string& server, const std::string& session) override;
	/// The session kept for a server. @param server The server's address. @return It, or nullopt.
	[[nodiscard]] std::optional<std::string> kept(const std::string& server) const override;
	/// Every provider's state, as the "auth" variable shows it; never a token.
	[[nodiscard]] json status() const override;
	/// Sets what runs, on the main thread, after a sign-in's state changes.
	/// @param callback The callback, or empty.
	void onStatus(std::function<void()> callback) override;

private:
	/// One provider's sign-in (OAuthSignIn.cpp).
	struct Entry;

	/// Starts the browser flow.
	/// @param entry The provider's entry.
	void startBrowser(Entry& entry);
	/// Starts the device flow.
	/// @param entry The provider's entry.
	void startDevice(Entry& entry);
	/// Polls the token endpoint for a device sign-in.
	/// @param entry The provider's entry.
	void pollDevice(Entry& entry);
	/// Exchanges a refresh token for new tokens.
	/// @param entry The provider's entry.
	void refresh(Entry& entry);
	/// Posts a form to an endpoint of the provider.
	/// @param entry The provider's entry (it owns the request).
	/// @param url The endpoint.
	/// @param fields The form.
	/// @param done Called with the answer's body, or nullopt, the failure's body and an error.
	void post(Entry& entry, const std::string& url, const std::vector<std::pair<std::string, std::string>>& fields,
	          std::function<void(std::optional<std::string> body, std::string failure, std::string error)> done);
	/// Takes a token endpoint's answer.
	/// @param entry The provider's entry.
	/// @param body The answer.
	/// @param nonce The nonce sent, or empty.
	void accept(Entry& entry, const std::string& body, const std::string& nonce);
	/// Ends a sign-in or a refresh that failed: tokens forgotten, the secret erased.
	/// @param entry The provider's entry.
	/// @param error Why, for people.
	void fail(Entry& entry, const std::string& error);
	/// Stops whatever the entry is doing (a request, a redirect listener, a timer).
	/// @param entry The provider's entry.
	void stop(Entry& entry);
	/// Tells the waiting callbacks, then whoever watches the status.
	/// @param entry The provider's entry.
	/// @param error nullopt for signed in, else why not.
	void finish(Entry& entry, const std::optional<std::string>& error);
	/// Keeps the refresh token and account in the SecretStore.
	/// @param entry The provider's entry.
	void keep(const Entry& entry);
	/// The key of an entry's secret.
	/// @param name The provider's name.
	/// @return "affrescoui/<application>/<name>".
	[[nodiscard]] std::string key(const std::string& name) const;
	/// Calls the status callback.
	void changed() const;

	Executor& executor_;                                         ///< See the constructor.
	network::Network& network_;                                  ///< See the constructor.
	SignInOptions options_;                                      ///< See the constructor.
	std::function<void()> onStatus_;                             ///< See onStatus().
	std::unique_ptr<OAuthTimer> timer_;                          ///< Polls and refreshes.
	std::map<std::string, std::unique_ptr<Entry>> entries_;      ///< By provider name.
};

/// The system's secret store: the Keychain on macOS, the Credential Manager on Windows, the Secret Service
/// (libsecret, when installed) on Linux; else a MemorySecretStore.
/// @param service The service its secrets are kept under, e.g. the application's name.
/// @return The store.
[[nodiscard]] std::shared_ptr<SecretStore> systemSecretStore(const std::string& service);

/// Opens a URL in the system's default browser, without a shell.
/// @param url An https:// (or loopback http://) URL.
void openInBrowser(const std::string& url);

/// Opens a web address in the system's default browser, without a shell: any well-formed http:// or https://
/// URL (parseUrl()). The caller asks the person first (the openUrl step does); anything else is refused and logged.
/// @param url The address.
/// @return Whether the browser was started with it.
bool openWebAddress(const std::string& url);

} // namespace affresco::net
