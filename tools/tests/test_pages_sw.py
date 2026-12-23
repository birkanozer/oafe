"""pages/sw.js: the offline copy of the compare page. cache.addAll() stores nothing when one file is missing, and the
error is swallowed there, so a wrong list would break offline use without a sign."""
import os
import re
import unittest

PAGES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "pages")
FILE = r'"((?:\./)?[\w./-]+\.(?:js|css|html|json))"'


def read(name):
    with open(os.path.join(PAGES, name), encoding="utf-8") as f:
        return f.read()


class ServiceWorkerTest(unittest.TestCase):
    def setUp(self):
        self.lists = {}
        for name, body in re.findall(r"^const (\w+) = \[(.*?)\];", read("sw.js"), re.M | re.S):
            self.lists[name] = set(re.findall(FILE, body)).union(*(self.lists[k] for k in re.findall(r"\.\.\.(\w+)", body)))

    # a page and every page file it loads: scripts, styles, import, import(), a Worker, every language
    def loaded(self, page="compare.html"):
        seen, todo = set(), [page]
        while todo:
            name = todo.pop()
            if name in seen:
                continue
            seen.add(name)
            if name.endswith(".html"):
                todo += re.findall(r'<(?:script|link)\b[^>]*?(?:src|href)=' + FILE, read(name))
            elif name.endswith(".js"):
                here = os.path.dirname(name)
                todo += [os.path.normpath(os.path.join(here, f)) for f in re.findall(r'(?:\bfrom |\bimport |\bimport\(|new Worker\()' + FILE, read(name))]
            if name == "text.js":
                todo += ["lang/" + f for f in os.listdir(os.path.join(PAGES, "lang"))]
        return seen

    def test_every_listed_file_exists(self):
        listed = set().union(*self.lists.values()) - {"ngc.json"}  # built by pages.yml
        self.assertGreater(len(listed), 20)
        self.assertEqual([f for f in sorted(listed) if not os.path.isfile(os.path.join(PAGES, f))], [])

    def test_the_compare_page_is_stored_at_install(self):
        need = self.loaded()
        self.assertTrue({"compare.js", "compare.worker.js", "contrib.js", "pages.css", "lang/tr.js"} <= need, need)
        at_install = set().union(*(self.lists[k] for k in re.findall(r"addAll\((\w+)\)", read("sw.js"))))
        self.assertEqual(need - at_install, set())
        self.assertEqual(need - self.lists["FILES"], set())  # the fetch handler serves only these

    def test_the_calculator_and_the_explainer_are_kept_when_fetched(self):
        need = self.loaded("calc.html") | self.loaded("explain.html")
        self.assertTrue({"calc.js", "tonight.js", "explain.js", "rig.js"} <= need, need)
        self.assertEqual(need - self.lists["FILES"], set())


if __name__ == "__main__":
    unittest.main()
