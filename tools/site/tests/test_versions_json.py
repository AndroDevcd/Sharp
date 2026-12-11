"""python -m unittest discover -s tools/site/tests"""
import hashlib
import json
import os
import sys
import tempfile
import unittest
import io
import tarfile
import zipfile

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
import versions_json  # noqa: E402

CHANGELIST = """##### Current development (not released)
    # Tools
        * something
##### Version 0.7.0 (December 20, 2026)
    * x
##### Version 0.6.10 (December 4, 2026)
    * y
"""


def fake_zip(folder, version, vm, platform="linux-x64", built="2026-12-01", name=None, says=None):
    """a release archive of one platform (.zip for Windows, .tar.gz for the others); `says`: the platform VERSION.txt claims (default: the real one; "" none)"""
    os.makedirs(os.path.join(folder, version), exist_ok=True)         # every release has a folder of its own
    if name is None:
        name = "sharp-%s-%s.%s" % (version, platform, "zip" if platform.startswith("windows-") else "tar.gz")
    path = os.path.join(folder, version, name)
    said = platform if says is None else says
    line = "platform: %s\r\n" % said if said else ""
    top = "sharp-%s-%s" % (version, platform)
    version_text = ("Sharp %s\r\n\r\n%slanguage: %s\r\nvirtual machine:                          %s\r\nbuilt:                                    %s\r\n"
                    % (version, line, version, vm, built))
    if name.endswith(".tar.gz"):
        with tarfile.open(path, "w:gz") as z:
            for member, text in (("VERSION.txt", version_text), ("readme", "hi " + platform)):
                data = text.encode("utf-8")
                info = tarfile.TarInfo("%s/%s" % (top, member))
                info.size = len(data)
                z.addfile(info, io.BytesIO(data))
    else:
        with zipfile.ZipFile(path, "w") as z:
            z.writestr("%s/VERSION.txt" % top, version_text)
            z.writestr("%s/readme" % top, "hi " + platform)
    return path


def sha(path):
    with open(path, "rb") as f:
        return hashlib.sha256(f.read()).hexdigest()


class VersionsJson(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.dir = self.tmp.name
        self.rel = os.path.join(self.dir, "releases")
        os.mkdir(self.rel)
        self.changes = os.path.join(self.dir, "CHANGELIST.md")
        self.managed = os.path.join(self.dir, "managed_since.txt")
        self.history = os.path.join(self.dir, "released_versions.json")
        with open(self.changes, "w") as f:
            f.write(CHANGELIST)

    def tearDown(self):
        self.tmp.cleanup()

    def managed_since(self, version):
        with open(self.managed, "w") as f:
            f.write(version + "\n")

    def make(self):
        text, count, notice = versions_json.make(self.rel, self.changes, self.managed, self.history)
        return json.loads(text), text, count, notice

    def test_order_latest_sizes_sha_and_keys(self):
        a = fake_zip(self.rel, "0.6.10", "4.0.30r19")
        b = fake_zip(self.rel, "0.7.0", "4.0.43r19")
        self.managed_since("0.6.10")
        data, text, count, _ = self.make()
        self.assertEqual(list(data), ["format", "latest", "releases"])
        self.assertEqual(data["format"], 2)
        self.assertEqual(data["latest"], "0.7.0")
        self.assertEqual([r["version"] for r in data["releases"]], ["0.7.0", "0.6.10"])
        self.assertEqual(count, 2)
        top = data["releases"][0]
        self.assertEqual(list(top), ["version", "released", "vm", "notes", "downloads"])
        self.assertEqual(list(top["downloads"]), ["linux-x64"])
        self.assertEqual(list(top["downloads"]["linux-x64"]), ["url", "size", "sha256"])
        self.assertEqual(top["released"], "2026-12-20")
        self.assertEqual(top["vm"], "4.0.43r19")
        self.assertEqual(top["notes"], "https://github.com/AndroDevcd/Sharp/releases/tag/v0.7.0")
        one = top["downloads"]["linux-x64"]
        self.assertEqual(one["url"], "https://github.com/AndroDevcd/Sharp/releases/download/v0.7.0/sharp-0.7.0-linux-x64.tar.gz")
        self.assertEqual(one["size"], os.path.getsize(b))
        self.assertEqual(one["sha256"], sha(b))
        self.assertEqual(data["releases"][1]["downloads"]["linux-x64"]["size"], os.path.getsize(a))
        self.assertIn('\n  "format": 2,', text)       # 2-space indent

    def test_one_download_per_platform_in_a_stable_order(self):
        paths = {}
        for platform in ("linux-arm32", "windows-x64", "linux-x86", "linux-arm64", "linux-x64"):
            paths[platform] = fake_zip(self.rel, "0.7.0", "4.0.43r19", platform=platform)
        self.managed_since("0.7.0")
        data, _, count, notice = self.make()
        self.assertEqual(count, 1)
        self.assertEqual(notice, "")
        downloads = data["releases"][0]["downloads"]
        self.assertEqual(list(downloads), ["windows-x64", "linux-x64", "linux-arm64", "linux-arm32", "linux-x86"])
        for platform, path in paths.items():
            self.assertEqual(downloads[platform]["sha256"], sha(path))
            self.assertEqual(downloads[platform]["size"], os.path.getsize(path))
            self.assertTrue(downloads[platform]["url"].endswith("/sharp-0.7.0-%s.%s" % (platform, "zip" if platform.startswith("windows-") else "tar.gz")))

    def test_a_release_with_fewer_platforms_lists_only_those(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="windows-x64")
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-x64")
        fake_zip(self.rel, "0.6.10", "4.0.30r19", platform="linux-x64")
        self.managed_since("0.6.10")
        data, _, _, _ = self.make()
        self.assertEqual(list(data["releases"][0]["downloads"]), ["windows-x64", "linux-x64"])
        self.assertEqual(list(data["releases"][1]["downloads"]), ["linux-x64"])

    def test_a_zip_whose_version_file_names_another_platform_is_left_out_and_said(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-x64")
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-arm64", says="linux-x64")
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-arm32", says="")
        self.managed_since("0.7.0")
        data, _, count, notice = self.make()
        self.assertEqual(count, 1)
        self.assertEqual(list(data["releases"][0]["downloads"]), ["linux-x64"])
        self.assertIn("sharp-0.7.0-linux-arm64.tar.gz is left out", notice)
        self.assertIn("platform: linux-x64", notice)
        self.assertIn("sharp-0.7.0-linux-arm32.tar.gz is left out", notice)
        self.assertIn("no platform line", notice)

    def test_a_release_with_no_usable_zip_is_not_listed(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-x64", says="windows-x64")
        self.managed_since("0.7.0")
        data, _, count, notice = self.make()
        self.assertEqual(count, 0)
        self.assertEqual(data["releases"], [])
        self.assertIn("left out", notice)

    def test_the_old_zip_without_a_platform_is_never_listed(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19", name="sharp-0.7.0.zip", says="")
        fake_zip(self.rel, "0.6.10", "4.0.30r19")
        self.managed_since("0.6.0")
        data, _, _, _ = self.make()
        self.assertEqual([r["version"] for r in data["releases"]], ["0.6.10"])

    def test_numeric_order(self):
        for v in ("0.6.9", "0.6.10", "0.7.0"):
            fake_zip(self.rel, v, "4.0.1")
        self.managed_since("0.6.9")
        data, _, _, _ = self.make()
        self.assertEqual([r["version"] for r in data["releases"]], ["0.7.0", "0.6.10", "0.6.9"])

    def test_date_falls_back_to_built_line(self):
        fake_zip(self.rel, "0.6.11", "4.0.1", built="2026-12-09")
        self.managed_since("0.6.0")
        data, _, _, _ = self.make()
        self.assertEqual(data["releases"][0]["released"], "2026-12-09")

    def test_merge_with_history_and_zip_wins(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19")
        with open(self.history, "w") as f:
            json.dump([{"version": "0.6.10", "released": "2026-12-04", "vm": "4.0.30r19",
                        "downloads": {"linux-x64": {"size": 5, "sha256": "ab" * 32}, "windows-x64": {"size": 6, "sha256": "cd" * 32}},
                        "notes": "https://example.org/n"},
                       {"version": "0.7.0", "released": "1999-01-01", "vm": "x",
                        "downloads": {"linux-x64": {"size": 1, "sha256": "00"}}},
                       {"version": "0.6.9", "size": 1, "sha256": "00"}], f)       # (the format 1 shape: not usable)
        self.managed_since("0.6.0")
        data, _, _, _ = self.make()
        self.assertEqual([r["version"] for r in data["releases"]], ["0.7.0", "0.6.10"])
        self.assertEqual(data["releases"][1]["downloads"]["linux-x64"]["size"], 5)
        self.assertEqual(list(data["releases"][1]["downloads"]), ["windows-x64", "linux-x64"])
        self.assertEqual(data["releases"][1]["notes"], "https://example.org/n")
        self.assertEqual(data["releases"][0]["released"], "2026-12-20")      # the zip, not the hand-kept entry

    def test_nothing_without_managed_since(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19")
        data, _, count, notice = self.make()
        self.assertEqual(count, 0)
        self.assertEqual(data["releases"], [])
        self.assertIsNone(data["latest"])
        self.assertEqual(data["format"], 2)
        self.assertIn("no versions are managed yet", notice)

    def test_nothing_when_all_older(self):
        fake_zip(self.rel, "0.6.10", "4.0.30r19")
        self.managed_since("0.7.0")
        data, _, count, notice = self.make()
        self.assertEqual(count, 0)
        self.assertEqual(data["releases"], [])
        self.assertTrue(notice)

    def test_dev_and_snapshot_names_never_listed(self):
        fake_zip(self.rel, "0.7.0", "4.0.43r19")
        fake_zip(self.rel, "0.7.1-dev", "4.0.44", name="sharp-0.7.1-dev.zip")
        fake_zip(self.rel, "0.7.1", "4.0.44", name="sharp-0.7.1-dev-linux-x64.zip")
        fake_zip(self.rel, "0.7.2", "4.0.44", name="sharp-snapshot-0.7.2.zip")
        fake_zip(self.rel, "0.7.3", "4.0.44", name="sharp-0.7.3-snapshot.zip")
        os.mkdir(os.path.join(self.rel, "sharp-0.7.4-dev"))
        self.managed_since("0.7.0")
        data, _, _, _ = self.make()
        self.assertEqual([r["version"] for r in data["releases"]], ["0.7.0"])

    def test_byte_stable(self):
        fake_zip(self.rel, "0.6.10", "4.0.30r19")
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="windows-x64")
        fake_zip(self.rel, "0.7.0", "4.0.43r19", platform="linux-x64")
        self.managed_since("0.6.10")
        self.assertEqual(self.make()[1], self.make()[1])


if __name__ == "__main__":
    unittest.main()
