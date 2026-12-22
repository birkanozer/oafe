"""Copies the wiki pictures pages/index.html shows into pages/img/ (git-ignored). Run by pages.yml, and by hand before a local look."""
import re
import shutil
from pathlib import Path

root = Path(__file__).resolve().parent.parent
out = root / "pages" / "img"
out.mkdir(exist_ok=True)
names = re.findall(r'src="img/([^"]+)"', (root / "pages" / "index.html").read_text(encoding="utf-8"))
assert names, "no pictures in pages/index.html"
for n in names:
    shutil.copy(root / "docs" / "wiki" / "images" / n, out / n)  # a missing picture stops the deploy
