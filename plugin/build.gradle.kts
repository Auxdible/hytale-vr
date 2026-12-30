plugins {
    java
}

group = "dev.hytalevr"
// The same as the mod's: the two only work together from the same build.
version = file("../version.txt").readText().trim()

java {
    toolchain {
        languageVersion = JavaLanguageVersion.of(25)
    }
}

repositories {
    mavenCentral()
    maven {
        name = "hytale"
        url = uri("https://maven.hytale.com/release")
    }
}

dependencies {
    // Provided by the Hytale server at runtime; never bundled.
    compileOnly("com.hypixel.hytale:Server:+")
    // Tests write packets out with Hytale's own code.
    testImplementation("com.hypixel.hytale:Server:+")
    testImplementation(platform("org.junit:junit-bom:5.11.4"))
    testImplementation("org.junit.jupiter:junit-jupiter")
    testRuntimeOnly("org.junit.platform:junit-platform-launcher")
}

tasks.test {
    useJUnitPlatform()
}

tasks.processResources {
    val release = mapOf("version" to project.version.toString())
    inputs.properties(release)
    filesMatching(listOf("manifest.json", "hytalevr-version.txt")) { expand(release) }
}

tasks.jar {
    archiveFileName = "HytaleVR.jar"
}
