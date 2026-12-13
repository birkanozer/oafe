import sys
import tempfile
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import sync_wiki  # noqa: E402


class MirrorTest(unittest.TestCase):
    def test_mirror_adds_changes_removes_and_keeps_git(self):
        with tempfile.TemporaryDirectory() as t:
            src, dst = Path(t) / "src", Path(t) / "dst"
            (src / "images").mkdir(parents=True)
            (src / "Home.md").write_text("new")
            (src / "Same.md").write_text("same")
            (src / "images" / "a.png").write_bytes(b"png")
            (dst / ".git").mkdir(parents=True)
            (dst / ".git" / "HEAD").write_text("ref")
            (dst / "Home.md").write_text("old")
            (dst / "Same.md").write_text("same")
            (dst / "old").mkdir()
            (dst / "old" / "Gone.md").write_text("gone")
            self.assertEqual(sync_wiki.mirror(src, dst), 3)  # Home changed, a.png added, Gone removed
            self.assertEqual((dst / "Home.md").read_text(), "new")
            self.assertTrue((dst / "images" / "a.png").is_file())
            self.assertFalse((dst / "old").exists())
            self.assertEqual((dst / ".git" / "HEAD").read_text(), "ref")
            self.assertEqual(sync_wiki.mirror(src, dst), 0)

    def test_mirror_never_writes_through_a_link(self):
        with tempfile.TemporaryDirectory() as t:
            src, dst, out = Path(t) / "src", Path(t) / "dst", Path(t) / "outside.txt"
            src.mkdir()
            dst.mkdir()
            out.write_text("keep")
            (src / "Home.md").write_text("new")
            (dst / "Home.md").symlink_to(out)
            sync_wiki.mirror(src, dst)
            self.assertEqual(out.read_text(), "keep")
            self.assertFalse((dst / "Home.md").is_symlink())
            self.assertEqual((dst / "Home.md").read_text(), "new")


if __name__ == "__main__":
    unittest.main()
