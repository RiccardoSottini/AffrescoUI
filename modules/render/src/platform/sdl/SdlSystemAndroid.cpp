/// @file
/// platform::sdl::system on Android, asked through JNI: the window's insets with the on-screen keyboard among them, the
/// person's animation setting, and the input method's start on another field. No Java of its own: it calls the
/// system's, and SDL's activity. SDL waits for Android's events without polling.

#include "platform/sdl/SdlSystem.hpp"

#include <SDL3/SDL_system.h>

#include <jni.h>

#include <algorithm>
#include <array>

namespace affresco::platform::sdl::system {

namespace {

/// Calls into Java from the program's thread. The first exception ends the talk: it is cleared, and what comes after
/// gives nothing. Local references go with it.
class Java {
public:
	/// Begins.
	Java() : env_(static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv())) {
		if(env_ && env_->PushLocalFrame(32) != 0) lost();
	}
	/// Ends.
	~Java() {
		if(env_) env_->PopLocalFrame(nullptr);
	}

	Java(const Java&) = delete;
	Java& operator=(const Java&) = delete;
	Java(Java&&) = delete;
	Java& operator=(Java&&) = delete;

	/// Whether nothing went wrong so far.
	[[nodiscard]] bool good() const noexcept { return env_ != nullptr && !failed_; }

	/// SDL's activity.
	/// @return It.
	[[nodiscard]] jobject activity() { return good() ? static_cast<jobject>(SDL_GetAndroidActivity()) : nullptr; }

	/// Calls a method that gives an object.
	/// @param on What has it.
	/// @param name Its name.
	/// @param signature Its signature.
	/// @param arguments Its arguments.
	/// @return The object, or nullptr.
	template <typename... Arguments>
	[[nodiscard]] jobject object(jobject on, const char* name, const char* signature, Arguments... arguments) {
		const jmethodID method = methodOf(on, name, signature);
		if(!method) return nullptr;
		jobject given = env_->CallObjectMethod(on, method, arguments...);
		return check() ? given : nullptr;
	}
	/// Calls a method that gives nothing.
	/// @param on What has it.
	/// @param name Its name.
	/// @param signature Its signature.
	/// @param arguments Its arguments.
	template <typename... Arguments>
	void call(jobject on, const char* name, const char* signature, Arguments... arguments) {
		if(const jmethodID method = methodOf(on, name, signature)) {
			env_->CallVoidMethod(on, method, arguments...);
			check();
		}
	}
	/// Calls a method without arguments that gives a whole number.
	/// @param on What has it.
	/// @param name Its name.
	/// @return The number; 0 if it failed.
	[[nodiscard]] int number(jobject on, const char* name) {
		const jmethodID method = methodOf(on, name, "()I");
		const jint given = method ? env_->CallIntMethod(on, method) : 0;
		return check() ? given : 0;
	}
	/// Reads a field that is a whole number.
	/// @param of What has it.
	/// @param name Its name.
	/// @return The number; 0 if it failed.
	[[nodiscard]] int numberField(jobject of, const char* name) {
		if(!good() || !of) return 0;
		const jfieldID field = env_->GetFieldID(env_->GetObjectClass(of), name, "I");
		return check() ? env_->GetIntField(of, field) : 0;
	}
	/// The class of an object of the program, or a superclass of it.
	/// @param of The object.
	/// @return Its class.
	[[nodiscard]] jclass classOf(jobject of) { return good() && of ? env_->GetObjectClass(of) : nullptr; }
	/// A class of the system.
	/// @param name Its name, with slashes.
	/// @return It.
	[[nodiscard]] jclass find(const char* name) {
		if(!good()) return nullptr;
		jclass found = env_->FindClass(name);
		return check() ? found : nullptr;
	}
	/// A method of a class.
	/// @param in The class.
	/// @param name Its name.
	/// @param signature Its signature.
	/// @return It, or nullptr.
	[[nodiscard]] jmethodID staticMethod(jclass in, const char* name, const char* signature) {
		if(!good() || !in) return nullptr;
		const jmethodID method = env_->GetStaticMethodID(in, name, signature);
		return check() ? method : nullptr;
	}
	/// Reads a field of a class that is an object.
	/// @param in The class.
	/// @param name Its name.
	/// @param signature Its type.
	/// @return The object, or nullptr.
	[[nodiscard]] jobject staticField(jclass in, const char* name, const char* signature) {
		if(!good() || !in) return nullptr;
		const jfieldID field = env_->GetStaticFieldID(in, name, signature);
		return check() ? env_->GetStaticObjectField(in, field) : nullptr;
	}
	/// Java's own interface.
	/// @return It.
	[[nodiscard]] JNIEnv& env() const noexcept { return *env_; }
	/// Clears an exception of the call before, and remembers it.
	/// @return Whether there was none.
	bool check() {
		if(!env_) return false;
		if(env_->ExceptionCheck() == JNI_TRUE) {
			env_->ExceptionClear();
			failed_ = true;
		}
		return !failed_;
	}

private:
	/// An object's method.
	/// @param on The object.
	/// @param name Its name.
	/// @param signature Its signature.
	/// @return It, or nullptr.
	[[nodiscard]] jmethodID methodOf(jobject on, const char* name, const char* signature) {
		if(!good() || !on) return nullptr;
		const jmethodID method = env_->GetMethodID(env_->GetObjectClass(on), name, signature);
		return check() ? method : nullptr;
	}
	/// The talk couldn't begin.
	void lost() {
		env_->ExceptionClear();
		env_ = nullptr;
	}

	JNIEnv* env_;         ///< The thread's, or nullptr.
	bool failed_ = false; ///< An exception came.
};

/// Where a view's top-left corner is in its window.
/// @param java Java.
/// @param view The view.
/// @return Its x and y, in pixels.
std::array<int, 2> placeOf(Java& java, jobject view) {
	std::array<jint, 2> place{};
	if(!java.good() || !view) return {0, 0};
	jintArray given = java.env().NewIntArray(2);
	java.call(view, "getLocationInWindow", "([I)V", given);
	if(java.good() && given) java.env().GetIntArrayRegion(given, 0, 2, place.data());
	return {place[0], place[1]};
}

/// Which insets cover the window: the system's bars, a cutout and the on-screen keyboard. Not the places of the
/// system's gestures, which SDL counts too: those are seen and touched through.
/// @param java Java.
/// @return WindowInsets.Type's bits.
jint coveringTypes(Java& java) {
	jclass type = java.find("android/view/WindowInsets$Type");
	jint types = 0;
	for(const char* name : {"systemBars", "displayCutout", "ime"})
		if(const jmethodID method = java.staticMethod(type, name, "()I"))
			types |= java.env().CallStaticIntMethod(type, method);
	java.check();
	return types;
}

} // namespace

std::unique_ptr<Watch> watch(WatchEvents events) {
	static_cast<void>(events); // SDL tells the keyboard and the theme; compositions come as text and Backspaces
	return nullptr;
}

// The person turned the system's animations off ("Remove animations"), which sets their durations to 0
bool reducedMotion() {
	Java java;
	jobject resolver = java.object(java.activity(), "getContentResolver", "()Landroid/content/ContentResolver;");
	jclass global = java.find("android/provider/Settings$Global");
	const jmethodID get =
	    java.staticMethod(global, "getFloat", "(Landroid/content/ContentResolver;Ljava/lang/String;F)F");
	if(!java.good() || !resolver) return false;
	jstring name = java.env().NewStringUTF("animator_duration_scale");
	const jfloat scale = java.env().CallStaticFloatMethod(global, get, resolver, name, 1.0f);
	return java.check() && scale == 0.0f;
}

bool reducedTransparency() { return false; } // no such setting

// The insets are of the whole window; SDL's surface may be laid out inside some of them already
std::optional<SafeArea> covered(SDL_Window* window) {
	static_cast<void>(window);                               // the activity has one
	if(SDL_GetAndroidSDKVersion() < 30) return std::nullopt; // no keyboard among the insets before Android 11
	Java java;
	jobject activity = java.activity();
	jobject decor = java.object(java.object(activity, "getWindow", "()Landroid/view/Window;"), "getDecorView",
	                            "()Landroid/view/View;");
	jclass sdl = java.classOf(activity);
	const jmethodID contentView = java.staticMethod(sdl, "getContentView", "()Landroid/view/View;");
	jobject surface = contentView ? java.env().CallStaticObjectMethod(sdl, contentView) : nullptr;
	if(!java.check()) return std::nullopt;
	jobject given = java.object(decor, "getRootWindowInsets", "()Landroid/view/WindowInsets;");
	jobject insets = java.object(given, "getInsets", "(I)Landroid/graphics/Insets;", coveringTypes(java));
	if(!java.good() || !insets || !surface) return std::nullopt; // not on screen yet

	const std::array<int, 2> place = placeOf(java, surface);
	const int right = java.number(decor, "getWidth") - place[0] - java.number(surface, "getWidth");
	const int bottom = java.number(decor, "getHeight") - place[1] - java.number(surface, "getHeight");
	const auto over = [&](const char* side, int inside) {
		return static_cast<float>(std::max(java.numberField(insets, side) - std::max(inside, 0), 0));
	};
	const SafeArea area{over("top", place[1]), over("right", right), over("bottom", bottom), over("left", place[0])};
	return java.good() ? std::optional(area) : std::nullopt;
}

bool forgetText() {
	Java java;
	jobject activity = java.activity();
	jobject field = java.staticField(java.classOf(activity), "mTextEdit", "Lorg/libsdl/app/SDLDummyEdit;");
	if(!java.good() || !field) return false;
	jstring name = java.env().NewStringUTF("input_method");
	jobject methods = java.object(activity, "getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;", name);
	java.call(methods, "restartInput", "(Landroid/view/View;)V", field);
	return java.good() && methods;
}

bool wait(std::optional<double> timeoutSeconds) {
	static_cast<void>(timeoutSeconds);
	return false;
}

void wake() {}

} // namespace affresco::platform::sdl::system
