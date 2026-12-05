"""
WINDOWS: builds the CLion / IntelliJ plugin (tools/clion-plugin) - the zip a release ships in its
clion-plugin/ folder.

The plugin has its own version (tools/clion-plugin/gradle.properties, pluginVersion): change it by
hand when the plugin changed. The zip is
    tools/clion-plugin/build/distributions/sharp-clion-plugin-<pluginVersion>.zip
and is installed in the IDE by hand: Settings > Plugins > the gear > Install Plugin from Disk.

Gradle needs a Java (17 or newer) to start with. JAVA_HOME is used when it is set; otherwise the
one an installed JetBrains IDE or Android Studio brings along.
"""
import os
from pathlib import Path

from . import places
from .shell import output_of, say


def zip_path():
    return places.PLUGIN / "build" / "distributions" / ("sharp-clion-plugin-%s.zip" % places.plugin_version())


def _java_home():
    """JAVA_HOME when it holds a java; else the Java of a JetBrains IDE or Android Studio; else None."""
    given = os.environ.get("JAVA_HOME")
    if given and (Path(given) / "bin" / "java.exe").exists():
        return Path(given)
    brought_along = [*Path("C:/Program Files/JetBrains").glob("*/jbr"), Path("C:/Program Files/Android/Android Studio/jbr")]
    with_java = [folder for folder in brought_along if (folder / "bin" / "java.exe").exists()]
    return with_java[-1] if with_java else None


def build(with_tests=False):
    """
    Builds the zip; with_tests=True runs the plugin's tests first (a minute more).
    Returns the zip's path, or None after saying what went wrong.
    """
    java = _java_home()
    if java is None:
        say("no Java found: set JAVA_HOME to a JDK 17 or newer (a JetBrains IDE brings one in its jbr folder)")
        return None
    version = places.plugin_version()
    if not version:
        say("pluginVersion was not found in %s" % (places.PLUGIN / "gradle.properties"))
        return None
    tasks = ["test", "buildPlugin"] if with_tests else ["buildPlugin"]
    target = zip_path()
    target.unlink(missing_ok=True)

    gradle = output_of([places.PLUGIN / "gradlew.bat", *tasks, "--console=plain"], cwd=places.PLUGIN, env={"JAVA_HOME": java})
    telling = [line for line in gradle.text.splitlines()
               if line.startswith("e: ") or "FAILED" in line or "tests completed" in line or "BUILD" in line]
    say(*telling[-30:])
    by_hand = "run  gradlew.bat %s  in %s  to see why" % (" ".join(tasks), places.PLUGIN)
    # (gradle may build the zip although a test failed: a failed build is a failure all the same)
    if any(line.startswith("BUILD FAILED") for line in gradle.text.splitlines()):
        say("the plugin's build or its tests failed: " + by_hand)
        return None
    if not target.exists():
        say("the plugin did not build: " + by_hand)
        return None
    say("built: %s   (plugin %s, %d bytes)" % (target, version, target.stat().st_size))
    return target
