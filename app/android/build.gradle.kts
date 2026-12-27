allprojects {
    repositories {
        google()
        mavenCentral()
    }
}

val newBuildDir: Directory =
    rootProject.layout.buildDirectory
        .dir("../../build")
        .get()
rootProject.layout.buildDirectory.value(newBuildDir)

subprojects {
    val newSubprojectBuildDir: Directory = newBuildDir.dir(project.name)
    project.layout.buildDirectory.value(newSubprojectBuildDir)
}
// Plugin cu (vd file_picker 8.x) tu dat compileSdk 34, trong khi thu vien moi doi >= 36 -> ep moi plugin build voi 36.
// Dang ky TRUOC evaluationDependsOn de afterEvaluate kip gan truoc khi project duoc danh gia.
subprojects {
    if (project.name != "app") {
        afterEvaluate {
            extensions.findByName("android")?.let { ext ->
                try { ext.javaClass.getMethod("setCompileSdk", Integer::class.javaObjectType).invoke(ext, 36) } catch (e: Exception) { }
            }
        }
    }
}
subprojects {
    project.evaluationDependsOn(":app")
}

tasks.register<Delete>("clean") {
    delete(rootProject.layout.buildDirectory)
}
