plugins {
	id("com.android.application") version "9.5.3" apply false
}

// Beside CMake's folders, never in the sources
allprojects {
	layout.buildDirectory = rootDir.resolve("../../../../build-android/gradle/${if(this == rootProject) "root" else name}")
}
