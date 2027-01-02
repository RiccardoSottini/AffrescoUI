/// @file
/// player::Phone on Android, through PlayerActivity (JNI): the apps' files unpacked from the package, the Keystore, the
/// place of an open app and its bar. There is no camera: the page the code opens in the phone's browser leads here.

#include "../src/Phone.hpp"

#include <SDL3/SDL_iostream.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_system.h>

#include <jni.h>

#include <cstddef>
#include <fstream>
#include <iterator>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>

namespace player {

namespace {

/// A file of the package's, whole.
/// @param name Its path.
/// @return Its bytes.
/// @throws std::runtime_error If it can't be read.
std::string packaged(const std::string& name) {
	std::size_t size = 0;
	void* const bytes = SDL_LoadFile(name.c_str(), &size); // a path that isn't absolute is the package's
	if(bytes == nullptr) throw std::runtime_error("the package has no " + name);
	std::string text(static_cast<const char*>(bytes), size);
	SDL_free(bytes);
	return text;
}

/// Writes a file, with its folders.
/// @param file The file.
/// @param text What it holds.
/// @throws std::runtime_error If it can't be written.
void write(const std::filesystem::path& file, const std::string& text) {
	std::filesystem::create_directories(file.parent_path());
	std::ofstream out(file, std::ios::binary | std::ios::trunc);
	if(!(out << text) || !out.flush()) throw std::runtime_error("the phone has no room for the apps");
}

/// The apps' files as plain files, which the library reads: unpacked at the first start, and again after an update.
/// @param folder Where: a folder of its own.
void unpack(const std::filesystem::path& folder) {
	const std::string index = packaged("examples/index.txt"); // its first line changes with any file
	std::ifstream there(folder / "index.txt", std::ios::binary);
	if(std::string(std::istreambuf_iterator<char>(there), {}) == index) return;
	std::filesystem::remove_all(folder);
	std::istringstream lines(index);
	std::string name;
	std::getline(lines, name);
	while(std::getline(lines, name))
		if(!name.empty()) write(folder / name, packaged("examples/" + name));
	write(folder / "index.txt", index); // last: a start that was cut short unpacks again
}

/// An Android phone or tablet.
class AndroidPhone final : public Phone {
public:
	/// Unpacks the apps' files, if this version's aren't there.
	/// @param executor Delivers the bar's presses.
	/// @throws std::exception If they can't be unpacked.
	explicit AndroidPhone(affresco::Executor& executor) : executor_(executor) {
		const char* const files = SDL_GetAndroidInternalStoragePath();
		if(files == nullptr) throw std::runtime_error("there is no folder for the apps' data");
		assets_ = std::filesystem::path(files) / "program";
		data_ = std::filesystem::path(files) / "apps";
		unpack(assets_);
	}

	[[nodiscard]] std::filesystem::path assets() const override { return assets_; }
	[[nodiscard]] std::filesystem::path data() const override { return data_; }

	[[nodiscard]] bool canScan() const override { return false; }
	void scan(ScanWords /*words*/, std::function<bool(const std::string& text)> /*accepts*/,
	          std::function<void(Scan what, std::string text)> ended) override {
		ended(Scan::Missing, {});
	}

	[[nodiscard]] std::string readSecret() const override {
		std::string text;
		talk([&](JNIEnv& java, jobject activity, jclass type) {
			const auto kept =
			    static_cast<jbyteArray>(java.CallObjectMethod(activity, java.GetMethodID(type, "readSecret", "()[B")));
			if(java.ExceptionCheck() == JNI_TRUE || kept == nullptr) return;
			text.resize(static_cast<std::size_t>(java.GetArrayLength(kept)));
			java.GetByteArrayRegion(kept, 0, java.GetArrayLength(kept), reinterpret_cast<jbyte*>(text.data()));
		});
		return text;
	}
	bool keepSecret(const std::string& text) override {
		bool kept = false;
		talk([&](JNIEnv& java, jobject activity, jclass type) {
			const jmethodID keep = java.GetMethodID(type, "keepSecret", "([B)Z");
			kept = java.CallBooleanMethod(activity, keep, bytesOf(java, text)) == JNI_TRUE;
		});
		return kept;
	}
	void forgetSecret() override { call("forgetSecret"); }

	void showBar(const std::optional<Bar>& bar) override {
		if(!bar) return call("showFirstScreen");
		talk([&](JNIEnv& java, jobject activity, jclass type) {
			const jmethodID show = java.GetMethodID(type, "showApp", "([B[B[B)V");
			const jbyteArray title = bar->onlyBack ? nullptr : bytesOf(java, bar->title);
			java.CallVoidMethod(activity, show, bytesOf(java, bar->back), title, bytesOf(java, bar->action));
		});
	}
	void leave() override { call("leave"); }

	/// Hears a button of the bar's, on Java's thread.
	/// @param act Which of the callbacks.
	void pressed(std::function<void()> Phone::* act) {
		executor_.post([this, act] {
			if(this->*act) (this->*act)();
		});
	}

private:
	/// A text as Java's bytes: its own strings hold no plain UTF-8.
	/// @param java Java.
	/// @param text UTF-8.
	/// @return It.
	static jbyteArray bytesOf(JNIEnv& java, const std::string& text) {
		const auto size = static_cast<jsize>(text.size());
		jbyteArray bytes = java.NewByteArray(size);
		if(bytes) java.SetByteArrayRegion(bytes, 0, size, reinterpret_cast<const jbyte*>(text.data()));
		return bytes;
	}
	/// Talks to the activity; what Java throws is dropped, and local references go.
	/// @param say Is given Java, the activity and its class.
	template <typename Say> static void talk(Say say) {
		auto* const java = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
		if(java == nullptr || java->PushLocalFrame(16) != 0) return;
		if(auto* const activity = static_cast<jobject>(SDL_GetAndroidActivity()))
			say(*java, activity, java->GetObjectClass(activity));
		if(java->ExceptionCheck() == JNI_TRUE) java->ExceptionClear();
		java->PopLocalFrame(nullptr);
	}
	/// Calls a method of the activity's that takes and gives nothing.
	/// @param name Its name.
	static void call(const char* name) {
		talk([&](JNIEnv& java, jobject activity, jclass type) {
			java.CallVoidMethod(activity, java.GetMethodID(type, name, "()V"));
		});
	}

	affresco::Executor& executor_; ///< Delivers the bar's presses.
	std::filesystem::path assets_; ///< See assets().
	std::filesystem::path data_;   ///< See data().
};

/// The phone there is, for the bar's buttons. The process ends with it.
AndroidPhone* thePhone = nullptr;

} // namespace

std::unique_ptr<Phone> createPhone(affresco::Executor& executor) {
	auto phone = std::make_unique<AndroidPhone>(executor);
	thePhone = phone.get();
	return phone;
}

} // namespace player

/// PlayerActivity.onBarBack().
extern "C" JNIEXPORT void JNICALL Java_affrescoui_player_PlayerActivity_onBarBack(JNIEnv* /*java*/, jclass /*type*/) {
	if(player::thePhone) player::thePhone->pressed(&player::Phone::onBack);
}

/// PlayerActivity.onBarAction().
extern "C" JNIEXPORT void JNICALL Java_affrescoui_player_PlayerActivity_onBarAction(JNIEnv* /*java*/, jclass /*type*/) {
	if(player::thePhone) player::thePhone->pressed(&player::Phone::onAction);
}
