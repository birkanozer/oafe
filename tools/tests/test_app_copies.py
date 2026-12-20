"""Files the phone page (app/) keeps as byte copies of the GitHub Pages site's (pages/): the same model or reader on
both, kept equal here (change the pages/ file, then copy it)."""
import os
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
# (app copy, pages original)
PAIRS = [
    ("app/measure.js", "pages/measure.js"),  # m21: the star measures (the benchmark's measuring Worker)
    ("app/fits.js", "pages/fits.js"),  # m21: the FITS reader
    ("app/imgcore.js", "pages/imgcore.js"),  # m21: units and Bayer pattern, imported by measure.js
    ("app/reach.js", "pages/reach.js"),  # m22: the reach model
]


class Copies(unittest.TestCase):
    def test_equal(self):
        for app, pages in PAIRS:
            with self.subTest(app=app):
                with open(os.path.join(ROOT, app), "rb") as a, open(os.path.join(ROOT, pages), "rb") as b:
                    self.assertEqual(a.read(), b.read(), "%s differs from %s: copy it again" % (app, pages))


if __name__ == "__main__":
    unittest.main()
