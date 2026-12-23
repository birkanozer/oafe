"""pages/alert.js (the Pages' alert boxes) on a small fake DOM: three failures and one success at most, a source replaces
its box, a failure stays, a success leaves after 5 s in view, and the boxes move into an open dialog. Needs node (skipped
without)."""
import os
import shutil
import subprocess
import tempfile
import unittest

PAGES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "pages")

DRIVER = r"""
import assert from "node:assert/strict";
class El {
  constructor() { this.children = []; this.dataset = {}; this.attrs = {}; this.parentNode = null; this.on = {}; }
  remove() { const c = this.parentNode?.children; if (c) c.splice(c.indexOf(this), 1); this.parentNode = null; }
  append(...els) { for (const e of els) { e.remove(); e.parentNode = this; this.children.push(e); } }
  prepend(e) { e.remove(); e.parentNode = this; this.children.unshift(e); }
  setAttribute(k, v) { this.attrs[k] = v; }
  addEventListener(k, f) { this.on[k] = f; }
}
let dialogs = [];
globalThis.document = { body: new El(), createElement: () => new El(), querySelectorAll: () => dialogs };
const timers = [];
globalThis.setTimeout = (f, ms = 0) => timers.push({ f, ms });
const tick = () => { for (const x of timers.splice(0)) if (!x.ms) x.f(); else timers.push(x); };

const { alertBox, alertSays, clearAlert, placeAlerts } = await import("./alert.js");
const host = () => document.body.children[0];
const shown = () => host().children.map((b) => b.dataset.src);
const lines = (b) => b.children[1].children.map((p) => [p.attrs.role, p.textContent]);

alertBox("a", "one");
tick();
assert.deepEqual(lines(host().children[0]), [["alert", "one"]]);
assert.equal(timers.length, 0, "a failure has no timer");
assert.equal(host().children[0].children[2].ariaLabel, "Close");
alertBox("a", "two");
tick();
assert.deepEqual([shown(), lines(host().children[0])], [["a"], [["alert", "two"]]], "a source replaces its box");
alertBox("a", "three", { add: true });
tick();
assert.equal(lines(host().children[0]).length, 2);
alertBox("b", "x"); alertBox("c", "x"); alertBox("d", "x");
assert.deepEqual(shown(), ["d", "c", "b"], "three at most, the oldest goes");
host().children[0].children[2].onclick();
assert.deepEqual(shown(), ["c", "b"]);
clearAlert("b");
assert.deepEqual(shown(), ["c"]);
alertBox("e", "ok", { ok: true });
const ok = host().children[0];
assert.equal(ok.children.length, 2, "no close button on a success");
tick();
assert.equal(lines(ok)[0][0], "status");
const second = () => { const [x] = timers.splice(0); assert.equal(x.ms, 1000); x.f(); };
for (let i = 0; i < 4; i++) second();
document.hidden = true;
second(); second();
assert.deepEqual(shown(), ["e", "c"], "a hidden page does not count");
document.hidden = false;
second();
assert.deepEqual([shown(), timers.length], [["c"], 0]);
const dlg = new El(), stack = host();
dialogs = [dlg];
alertBox("f", "in the dialog");
assert.equal(stack.parentNode, dlg);
dialogs = [];
dlg.on.close();
assert.equal(stack.parentNode, document.body);
dialogs = [dlg]; // a sheet opened over a box that is up takes it along
placeAlerts();
assert.equal(stack.parentNode, dlg);
dialogs = [];
dlg.on.close();
assert.equal(stack.parentNode, document.body);

clearAlert("c"); clearAlert("f");
alertBox("plan", "no site");
assert.ok(alertSays("plan", "no site") && !alertSays("plan", "other") && !alertSays("calc", "no site"));
alertBox("ok1", "x", { ok: true }); alertBox("g", "x"); alertBox("h", "x");
assert.deepEqual(shown(), ["h", "g", "ok1", "plan"], "a success takes no failure's place");
alertBox("ok2", "x", { ok: true });
assert.deepEqual(shown(), ["ok2", "h", "g", "plan"], "one success, and it is never dropped");
alertBox("i", "x");
assert.deepEqual(shown(), ["i", "ok2", "h", "g"], "a fourth failure drops the oldest failure");
"""


@unittest.skipUnless(shutil.which("node"), "node not found: alert.js cannot run")
class AlertTest(unittest.TestCase):
    def test_boxes(self):
        with tempfile.TemporaryDirectory() as tmp:
            os.mkdir(os.path.join(tmp, "lang"))
            for f in ("alert.js", "text.js", "lang/en.js"):
                shutil.copy(os.path.join(PAGES, f), os.path.join(tmp, f))
            with open(os.path.join(tmp, "package.json"), "w") as f:
                f.write('{"type":"module"}')
            with open(os.path.join(tmp, "drive.js"), "w") as f:
                f.write(DRIVER)
            r = subprocess.run(["node", "drive.js"], cwd=tmp, capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr[-2000:])


if __name__ == "__main__":
    unittest.main()
