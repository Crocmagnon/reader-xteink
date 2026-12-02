"""Tests for dev/release_check.py: python3 -m unittest dev/test_release_check.py"""

import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import release_check  # noqa: E402

PARTITIONS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "partitions.csv")
TAG = b"CROSSPOINT-BOARD-V1:x4pro;"


class VersionTest(unittest.TestCase):
    def test_version_format(self):
        self.assertTrue(release_check.check_version("2026.12.1", ""))
        self.assertTrue(release_check.check_version("2026.1.1", ""))
        for bad in ("2.1.0", "2026.12", "v2026.12.1", "2026.12.1\n", "\u0662\u0660\u0662\u0666.12.1",
                    "2026.0.1", "2026.13.1", "2026.21.1", "2026.12.0", "2026.01.1"):
            self.assertFalse(release_check.check_version(bad, ""), bad)

    def test_version_must_increase(self):
        self.assertTrue(release_check.check_version("2026.12.2", "2026.12.1"))
        self.assertFalse(release_check.check_version("2026.12.1", "2026.12.1"))
        self.assertFalse(release_check.check_version("2026.11.9", "2026.12.1"))
        self.assertTrue(release_check.check_version("2026.12.1", ""))


class ImageTest(unittest.TestCase):
    def image(self, content):
        f = tempfile.NamedTemporaryFile(delete=False)
        f.write(content)
        f.close()
        self.addCleanup(os.unlink, f.name)
        return f.name

    def test_image_ok(self):
        self.assertTrue(release_check.check_image(self.image(b"\0" * 100 + TAG), PARTITIONS))

    def test_image_too_large(self):
        content = TAG + b"\0" * (0x640001 - len(TAG))
        self.assertFalse(release_check.check_image(self.image(content), PARTITIONS))

    def test_image_board_tag(self):
        self.assertFalse(release_check.check_image(self.image(b"\0" * 100), PARTITIONS))
        other = b"CROSSPOINT-BOARD-V1:x4c;"
        self.assertFalse(release_check.check_image(self.image(other), PARTITIONS))


if __name__ == "__main__":
    unittest.main()
