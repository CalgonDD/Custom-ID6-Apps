plugins {
    id("com.android.application")
    id("org.jetbrains.kotlin.android")
}

android {
    namespace = "com.calgondd.id6installer"
    compileSdk = 35
    defaultConfig {
        applicationId = "com.calgondd.id6installer"
        minSdk = 29
        targetSdk = 35
        // A release takes the GitHub tag (tools/build_android_release.py); code = the tag as a number
        // (v2.1.1 -> 20101), so every release installs over the last whatever branch it is built from.
        versionCode = System.getenv("ID6_VERSION_CODE")?.toInt() ?: 1
        versionName = System.getenv("ID6_RELEASE_TAG")?.removePrefix("v") ?: "0.1.0"
        ndk { abiFilters += "arm64-v8a" }
        testInstrumentationRunner = "androidx.test.runner.AndroidJUnitRunner"
    }
    // The release key is never in git: its file and passwords come only from these environment variables.
    signingConfigs {
        create("release") {
            System.getenv("ID6_KEYSTORE")?.let { storeFile = file(it) }
            storePassword = System.getenv("ID6_KEYSTORE_PASS")
            keyAlias = System.getenv("ID6_KEY_ALIAS")
            keyPassword = System.getenv("ID6_KEY_PASS")
        }
    }
    buildTypes {
        release {
            isMinifyEnabled = false
            if (System.getenv("ID6_KEYSTORE") != null) signingConfig = signingConfigs.getByName("release")
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions { jvmTarget = "17" }
    // The installer page comes from source/web at build time (one copy in git).
    sourceSets["main"].assets.srcDir(layout.buildDirectory.dir("generated/webassets"))
}

val copyWeb by tasks.registering(Sync::class) {
    from(rootDir.resolve("../source/web"))
    into(layout.buildDirectory.dir("generated/webassets/web"))
}
tasks.named("preBuild") { dependsOn(copyWeb) }

dependencies {
    implementation("androidx.webkit:webkit:1.12.1")
    implementation("androidx.core:core:1.13.1")
    testImplementation("junit:junit:4.13.2")
    androidTestImplementation("androidx.test.ext:junit:1.2.1")
    androidTestImplementation("androidx.test:runner:1.6.2")
}
