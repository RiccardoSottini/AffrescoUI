// The Android shell of the player (../README.md). tools/mobile/build.sh runs it after CMake.
pluginManagement {
	repositories {
		google()
		mavenCentral()
		gradlePluginPortal()
	}
}
dependencyResolutionManagement {
	repositoriesMode = RepositoriesMode.FAIL_ON_PROJECT_REPOS
	repositories {
		google()
		mavenCentral()
	}
}
rootProject.name = "AffrescoUI"
include(":app")
