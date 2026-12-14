import org.jetbrains.kotlin.gradle.dsl.JvmTarget
import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

// Release signing: CI passes these as environment variables, locally they can live in
// keystore.properties (git-ignored). Without them the release build is left unsigned.
val keystoreProps = Properties().apply {
    val f = rootProject.file("keystore.properties")
    if (f.exists()) f.inputStream().use { load(it) }
}
fun signingValue(env: String, prop: String): String? =
    System.getenv(env)?.takeIf { it.isNotBlank() } ?: keystoreProps.getProperty(prop)

android {
    namespace = "com.adman234.hxbridge"
    compileSdk = 36

    defaultConfig {
        applicationId = "com.adman234.hxbridge"
        minSdk = 34
        // 37 would put the bridge behind Android 17's local network permission prompt.
        targetSdk = 36
        versionCode = (findProperty("versionCode") as String?)?.toInt() ?: 1
        versionName = (findProperty("versionName") as String?) ?: "0.0.0-dev"
    }

    signingConfigs {
        val storeFile = signingValue("HXBRIDGE_KEYSTORE", "storeFile")
        if (storeFile != null) {
            create("release") {
                this.storeFile = file(storeFile)
                storePassword = signingValue("HXBRIDGE_KEYSTORE_PASSWORD", "storePassword")
                keyAlias = "hxbridge"
                keyPassword = storePassword
            }
        }
    }

    buildTypes {
        // Installs next to the released app instead of clashing with its signature.
        debug { applicationIdSuffix = ".debug" }
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
            signingConfig = signingConfigs.findByName("release")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    dependenciesInfo {
        includeInApk = false
        includeInBundle = false
    }

    lint { abortOnError = true }
}

kotlin {
    compilerOptions { jvmTarget.set(JvmTarget.JVM_17) }
}

// No libraries on purpose: the app is a WebView and two small screens.
dependencies {
    testImplementation(libs.junit)
}
