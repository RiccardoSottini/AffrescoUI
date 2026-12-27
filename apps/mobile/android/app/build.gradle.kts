import java.util.Properties

plugins {
	id("com.android.application")
}

// What CMake built (apps/mobile/CMakeLists.txt): the libraries, the apps and SDL's activity
val built = providers.gradleProperty("package").orNull
	?: throw GradleException("-Ppackage=<the build's apps/mobile/package folder> (tools/mobile/build.sh android gives it)")
val packed = Properties().apply {
	load(providers.fileContents(layout.projectDirectory.file("$built/package.properties")).asText.get().reader())
}

android {
	namespace = "affrescoui.player"
	compileSdk = 36
	buildToolsVersion = "36.1.0"

	defaultConfig {
		applicationId = "affrescoui.player"
		minSdk = 28
		targetSdk = 36
		versionName = packed.getProperty("version")
		versionCode = versionName!!.split(".").fold(0) { code, part -> code * 1000 + part.toInt() }
		ndk { abiFilters += packed.getProperty("abi") }
	}
	compileOptions {
		sourceCompatibility = JavaVersion.VERSION_17
		targetCompatibility = JavaVersion.VERSION_17
	}
	sourceSets.getByName("main") {
		java.srcDir(packed.getProperty("sdl"))
		jniLibs.srcDir(packed.getProperty("libraries"))
		assets.srcDir(packed.getProperty("assets"))
	}
	androidResources { noCompress += "txt" }
}
