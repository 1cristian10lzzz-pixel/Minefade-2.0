pluginManagement {
    repositories {
        google()
        // Google-hosted Maven Central mirror avoids transient 429s from repo.maven.apache.org.
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2") }
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        // Prefer the mirror for repeatable builds during Maven Central throttling.
        maven { url = uri("https://maven-central.storage-download.googleapis.com/maven2") }
        mavenCentral()
    }
}

rootProject.name = "MinefadeNativeEngine"
include(":app")
