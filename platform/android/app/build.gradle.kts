// Android 앱. 엔진(C++)은 저장소 루트의 CMakeLists.txt 를 데스크톱과 함께 쓴다.
//
// 판(flavor) 두 가지 — docs/02-porting-plan.md 3.4절
//   pub      : 엔진만. 원본 데이터는 사용자가 가져온다. 공개 가능
//   personal : 빌드할 때 private/protocoss/ 의 원본 데이터를 에셋으로 넣는다. 본인 기기 전용, 배포하지 않는다

import java.net.URI
import java.util.zip.ZipFile
import java.security.MessageDigest
import java.util.Properties
import javax.inject.Inject

plugins {
    id("com.android.application")
}

val repoRoot: File = rootDir.resolve("../..").canonicalFile
val privateDir: File = repoRoot.resolve("private")

// 판 번호는 저장소 맨 위 CMakeLists.txt 의 project(VERSION) 하나만 고친다. versionCode 는
// MAJOR x 10000 + MINOR x 100 + PATCH (1.0.0 -> 10000).
val projectVersion: String = Regex("""project\(protocoss\s+VERSION\s+(\d+)\.(\d+)\.(\d+)""")
    .find(repoRoot.resolve("CMakeLists.txt").readText())?.groupValues?.drop(1)?.joinToString(".")
    ?: error("project VERSION not found in CMakeLists.txt")
val projectVersionCode: Int = projectVersion.split(".").map { it.toInt() }.let { (a, b, c) -> a * 10000 + b * 100 + c }

// ---------------------------------------------------------------------------
// SDL3 소스: platform/android/.sdl/ 에 받아 둔다 (git 제외). 버전과 해시는 cmake/SDL3.cmake 와 같게 유지한다.
// CMake 구성과 IDE 동기화가 소스를 바로 필요로 하므로 Gradle 구성 단계에서 준비한다 (처음 한 번만 받는다).
// ---------------------------------------------------------------------------
val sdlVersion = "3.4.22"
val sdlSha256 = "60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427"
val sdlRoot: File = rootDir.resolve(".sdl")
val sdlSourceDir: File = sdlRoot.resolve("SDL3-$sdlVersion")

fun sha256(file: File): String =
    MessageDigest.getInstance("SHA-256").digest(file.readBytes()).joinToString("") { "%02x".format(it) }

if (!sdlSourceDir.resolve("CMakeLists.txt").isFile) {
    val archive = sdlRoot.resolve("SDL3-$sdlVersion.tar.gz")
    if (!archive.isFile || sha256(archive) != sdlSha256) {
        sdlRoot.mkdirs()
        val url = "https://github.com/libsdl-org/SDL/releases/download/release-$sdlVersion/SDL3-$sdlVersion.tar.gz"
        logger.lifecycle("Downloading $url")
        URI(url).toURL().openStream().use { input -> archive.outputStream().use { input.copyTo(it) } }
        val actual = sha256(archive)
        if (actual != sdlSha256) {
            archive.delete()
            throw GradleException("SDL3 archive hash mismatch: expected $sdlSha256, got $actual")
        }
    }
    copy {
        from(tarTree(resources.gzip(archive)))
        into(sdlRoot)
    }
}

// ---------------------------------------------------------------------------
// 서명: 키와 설정은 private/android/ 에 둔다 (git 제외). 없으면 release 빌드는 서명되지 않는다.
//   keystore-pub.properties      공개판
//   keystore-personal.properties 개인판
// 항목: storeFile(이 폴더 기준 상대 경로), storePassword, keyAlias, keyPassword
// ---------------------------------------------------------------------------
fun loadKeystore(name: String): Properties? {
    val file = privateDir.resolve("android/keystore-$name.properties")
    if (!file.isFile) return null
    return Properties().apply { file.inputStream().use { load(it) } }
}

// ---------------------------------------------------------------------------
// 개인판 데이터: private/protocoss/ 에서 게임 실행에 필요한 파일만 골라 에셋 game/ 으로 복사한다.
// 수정되지 않은 원본 .LST 가 ORIData/ 에 있으면 그것을 DATA/ 에 덮어쓴다.
// ---------------------------------------------------------------------------
abstract class SyncGameData : DefaultTask() {
    @get:Internal
    abstract val gameDir: DirectoryProperty

    @get:InputFiles
    @get:PathSensitive(PathSensitivity.RELATIVE)
    abstract val gameFiles: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @get:Inject
    abstract val fileSystem: FileSystemOperations

    @TaskAction
    fun sync() {
        val game = gameDir.get().asFile
        if (!game.resolve("HANGUL.FNT").isFile && !game.resolve("hangul.fnt").isFile) {
            throw GradleException(
                "Personal build needs the original game in ${game.path}. See docs/BUILD.md.")
        }
        fileSystem.sync {
            into(outputDir.get().asFile.resolve("game"))
            isCaseSensitive = false
            duplicatesStrategy = DuplicatesStrategy.INCLUDE
            from(game) {
                include("DATA/**", "GRP/**", "MAP/**", "S&W/**", "HANGUL.FNT", "ENGLISH.FNT", "PROTOCOS.FNT", "ENDING.EXE")
                exclude("DATA/SAVE*.DAT", "**/*.bak")
            }
            from(game.resolve("ORIData")) {
                include("*.LST")
                into("DATA")
            }
        }
        // 엔진이 에셋을 대소문자 무시로 찾을 수 있게 파일 목록을 남긴다 (src/core/fs/game_data.cpp).
        val root = outputDir.get().asFile.resolve("game")
        val index = root.walkTopDown().filter { it.isFile }
            .map { it.relativeTo(root).invariantSeparatorsPath }
            .sorted().joinToString("\n")
        root.resolve("protocoss-index.txt").writeText(index + "\n")
    }
}

val syncPersonalGameData = tasks.register<SyncGameData>("syncPersonalGameData") {
    val game = privateDir.resolve("protocoss")
    gameDir.set(game)
    gameFiles.from(fileTree(game))
    outputDir.set(layout.buildDirectory.dir("generated/personalGameData"))
}

android {
    namespace = "org.protocossport"
    compileSdk = 36
    ndkVersion = "29.0.14206865"

    defaultConfig {
        applicationId = providers.gradleProperty("protocoss.applicationId").get()
        minSdk = 26
        targetSdk = 36
        versionCode = projectVersionCode
        versionName = projectVersion

        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DPROTOCOSS_SDL_SOURCE_DIR=${sdlSourceDir.invariantSeparatorsPath}",
                    "-DANDROID_STL=c++_static",
                )
            }
        }
        ndk {
            abiFilters += listOf("arm64-v8a", "armeabi-v7a", "x86_64")
        }
    }

    buildFeatures {
        resValues = true
    }

    signingConfigs {
        for (name in listOf("pub", "personal")) {
            val props = loadKeystore(name) ?: continue
            create(name) {
                storeFile = privateDir.resolve("android").resolve(props.getProperty("storeFile"))
                storePassword = props.getProperty("storePassword")
                keyAlias = props.getProperty("keyAlias")
                keyPassword = props.getProperty("keyPassword")
            }
        }
    }

    flavorDimensions += "edition"
    productFlavors {
        create("pub") {
            dimension = "edition"
            resValue("string", "app_name", "프로토코스")
            externalNativeBuild { cmake { arguments += "-DPROTOCOSS_EDITION=pub" } }
            signingConfigs.findByName("pub")?.let { signingConfig = it }
        }
        create("personal") {
            dimension = "edition"
            applicationIdSuffix = ".personal"
            versionNameSuffix = "-personal"
            resValue("string", "app_name", "프로토코스 (개인)")
            externalNativeBuild { cmake { arguments += "-DPROTOCOSS_EDITION=personal" } }
            signingConfigs.findByName("personal")?.let { signingConfig = it }
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
        }
    }

    externalNativeBuild {
        cmake {
            path = repoRoot.resolve("CMakeLists.txt")
            version = "4.1.2"
        }
    }
}

androidComponents {
    onVariants { variant ->
        // SDL의 Java 계층 (SDLActivity 등)
        variant.sources.java?.addStaticSourceDirectory(
            sdlSourceDir.resolve("android-project/app/src/main/java").path)
    }
    onVariants(selector().withFlavor("edition" to "pub")) { variant ->
        // 원본 판본 대조용 해시 목록 (파일 이름·크기·해시만) data/manifest.json, 라이선스 고지 data/NOTICE.txt
        variant.sources.assets?.addStaticSourceDirectory(repoRoot.resolve("data").path)
    }
    onVariants(selector().withFlavor("edition" to "personal")) { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(syncPersonalGameData, SyncGameData::outputDir)
    }
}

// ---------------------------------------------------------------------------
// 공개판 APK 검사: 원본 유래 파일이 들어가지 않았는지 확인한다 (docs/02-porting-plan.md 3.4절).
// 에셋에는 manifest.json 과 NOTICE.txt 만 있어야 하고, 원본 데이터의 확장자를 가진 항목이 있으면 실패한다.
// ---------------------------------------------------------------------------
val checkPubApk = tasks.register("checkPubApk") {
    description = "Fails if a pub APK contains files derived from the original game"
    val apkDir = layout.buildDirectory.dir("outputs/apk/pub")
    inputs.files(fileTree(apkDir) { include("**/*.apk") }).optional()
    doLast {
        val banned = Regex("""(?i)\.(vis|fnt|mfa|eff|map|soc|mda|sda|lst|gup|g&m|spr|img|ani|pal|dat|mov|exe|fxp|grp)$""")
        val apks = apkDir.get().asFile.walkTopDown().filter { it.isFile && it.extension == "apk" }.toList()
        for (apk in apks) {
            val bad = ZipFile(apk).use { zip ->
                zip.entries().asSequence().map { it.name }
                    .filter { it.startsWith("assets/") && (it.startsWith("assets/game/") || banned.containsMatchIn(it)) }
                    .toList()
            }
            if (bad.isNotEmpty()) {
                throw GradleException("${apk.name} contains original game files: ${bad.take(10)}")
            }
            logger.lifecycle("checkPubApk: ${apk.name} OK")
        }
    }
}
tasks.matching { it.name.startsWith("assemblePub") }.configureEach { finalizedBy(checkPubApk) }
