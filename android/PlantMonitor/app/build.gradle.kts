plugins {
    id("com.android.application")
}

android {
    namespace = "com.isas.plantmonitor"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.isas.plantmonitor"
        minSdk = 24          // Android 7.0
        targetSdk = 34       // 34 keeps the classic (non edge-to-edge) layout
        versionCode = 6
        versionName = "1.4.1"
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
