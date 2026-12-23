"""app/ui.js under node, with a DOM stub just big enough to import it: notify (one box per source, 3 failures and 1 success, a
failure stays, a success leaves after 5 s that can be read, none while the confirm box asks) and the end-of-run rule (runStart,
runSeen, runOwn, runEnd), then jobs.js and ses.js with it (their other imports stubbed): how a camera job's end is said.
Skipped without node."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
STUBS = {  # what jobs.js and ses.js import besides ui.js and text.js
    "push.js": {"pushed": "true", "wantPush": "{}"},
    "optics.js": {"getOptics": "null"},
    "cam.js": {n: "{}" for n in ("stopLoop", "holdLoop", "closeSet", "utcNow", "sesBusy", "targetOf")},
    "prime.js": {"watching": "false"},
    "catalog.js": {"commonName": '""'},
    "images.js": {"openView": "{}", "savesByShare": "false"},
    "point.js": {"planFor": "null", "HINT": "{}", "dur": '"9 min"'},
    "reachplan.js": {n: "[]" for n in ("PLAN", "pairsOf", "fitsCard", "haveOf")},
}
DRIVER = """
class Node {
  constructor(tag) { Object.assign(this, { tag, kids: [], attrs: {}, style: {}, dataset: {}, hidden: false }); }
  append(...a) { for (const k of a) { if (k instanceof Node) k.parent = this; this.kids.push(k); } }
  prepend(k) { k.parent = this; this.kids.unshift(k); }
  replaceChildren(...a) { this.kids = []; this.append(...a); }
  get classList() { return { toggle() {}, add() {}, remove() {} }; }
  remove() { if (this.parent) this.parent.kids = this.parent.kids.filter((k) => k !== this); }
  get isConnected() { return !!this.parent && this.parent.kids.includes(this); }
  focus() {}
  before() {}
  after() {}
  contains() { return false; }
  setAttribute(k, v) { this.attrs[k] = v; }
  getAttribute(k) { return this.attrs[k] ?? null; }
  addEventListener(k, f) { this["on" + k] = f; }
  querySelectorAll() { return []; }
  querySelector() { return null; }
  get textContent() { return this.kids.map((k) => (k instanceof Node ? k.textContent : String(k))).join(""); }
  set textContent(s) { this.kids = [s]; }
}
const ids = {}, byId = (id) => (ids[id] ||= new Node(id));
globalThis.Node = Node;
globalThis.HTMLElement = Node;
globalThis.document = Object.assign(new Node("document"), {
  body: new Node("body"), documentElement: new Node("html"), createElement: (t) => new Node(t), createTextNode: (s) => s,
  getElementById: byId, querySelector: (s) => byId(s.replace("#", "")),
});
globalThis.window = globalThis;
globalThis.addEventListener = () => {};
globalThis.MutationObserver = class { observe() {} };
globalThis.location = { hash: "", protocol: "http:", host: "x" };
globalThis.localStorage = { getItem: () => null, setItem() {} };
const shown = [];
document.addEventListener = (k, f) => { if (k === "visibilitychange") shown.push(f); };
document.hidden = false;
byId("ask").hidden = true;
let timers = [];
globalThis.setTimeout = (f, ms) => (timers.push({ f, ms }), timers.length);
globalThis.clearTimeout = (i) => { if (timers[i - 1]) timers[i - 1].f = null; };
globalThis.setInterval = () => 0;
let now = 100;
Object.defineProperty(globalThis, "performance", { value: { now: () => now } });
const { notify, ask, emit, stopMark, runStart, runSeen, runOwn, runOpen, runEnd } = await import("./ui.js");
timers = [];
const boxes = () => [...byId("alertsOk").kids, ...byId("alertsNo").kids];
const up = () => (byId("alerts").hidden ? ["hidden"] : boxes().map((k) => k.kids[1].textContent + (k.getAttribute("class").endsWith(" ok") ? " +" : " -")));
const due = () => timers.filter((x) => x.f).map((x) => x.ms);
const fire = () => { for (const x of timers) if (x.f) { const f = x.f; x.f = null; f(); } };
const see = (hidden) => { document.hidden = hidden; shown.forEach((f) => f()); };
const out = {};
const clear = () => { for (const s of ["a", "b", "c", "d", "e"]) notify(s, ""); };
const run = (name, f) => { f(); out[name] = up(); };
run("one", () => notify("a", "no"));
run("replaced", () => { notify("b", "x"); notify("a", "yes", true); });
run("cleared", () => notify("a", ""));
clear();
run("three", () => { notify("a", "1"); notify("b", "2"); notify("c", "3"); notify("d", "4", true); });
run("newerSuccess", () => notify("e", "5", true));
run("fourth", () => notify("d", "6"));
clear();
run("leaves", () => { notify("a", "1"); notify("b", "2", true); out.ms = due(); fire(); });
run("closed", () => boxes()[0].kids[2].onclick());
run("unseen", () => { see(true); notify("b", "2", true); out.unseenDue = due(); });
run("seen", () => { see(false); out.seenDue = due(); });
run("asking", () => { notify("a", "1"); ask("?"); notify("c", "3"); out.askDue = due(); });
run("answered", () => { byId("askNo").onclick(); out.answeredDue = due(); });
clear();

const ends = {};
const end = (job, asked, id) => { const r = runEnd(job, asked, id); return r && (r.own ? "own" : "end"); };
ends.never = end("af", 200);
runStart("af");
ends.askedBefore = end("af", 90);
ends.quick = [end("af", 100), end("af", 300), runOpen("af")];
runStart("check", stopMark(), "older"); // the page's last result was not up to date
runSeen("check", "old"); // seen going: "old" is the run before it
ends.earlier = [end("check", 200, "old"), runOpen("check"), end("check", 200, "new")];
for (const j of ["af", "iris", "light"]) runStart(j);
emit("stop"); // the docked STOP: a motion's end is the user's own, an update and a session run on
ends.stop = [end("af", 200), end("iris", 200), end("light", 200)];
const m = stopMark();
emit("stop");
runStart("af", m); // a STOP while the start was on its way
ends.stopInFlight = end("af", 200);
runStart("dark");
runOwn("dark");
runOwn("dark", false); // the Cancel was refused
ends.cancelRefused = end("dark", 200);
out.ends = ends;

const api = {}; // what Iris answers to a GET
globalThis.fetch = async (u) => new Response(JSON.stringify(api[String(u).split("?")[0]] ?? {}), { status: 200 });
globalThis.ResizeObserver = class { observe() {} };
await import("./jobs.js");
await import("./ses.js");
const settle = async () => { for (let i = 0; i < 20; i++) await new Promise((r) => setImmediate(r)); };
const list = async (...kinds) => { emit("push:jobs", { jobs: kinds.map((kind) => ({ kind, state: "exposing", cancel: true })) }); await settle(); };
const job = async (name, kind, url, before, after, f = () => {}) => { // listed, f, gone: the boxes
  for (const s of ["sesTitle", "jobDark", "imRestack"]) notify(s, "");
  now += 1000;
  api[url] = before;
  await list(kind);
  f();
  now += 1000;
  api[url] = after;
  await list();
  out[name] = boxes().map((k) => k.kids[1].textContent.split(":")[0] + (k.getAttribute("class").endsWith(" ok") ? " +" : " -"));
};
const SES = "/api/cam/session", DARKS = "/api/cam/darks", ses = (state, error) => ({ state, error, id: "001_M42", done: 1 });
await job("sesFailsAfterStop", "light", SES, ses("exposing"), ses("failed", "space"), () => emit("stop"));
await job("sesOwnStop", "light", SES, ses("exposing"), ses("failed", "stopped"), () => runOwn("light"));
await job("sesOwnStopCard", "light", SES, ses("exposing"), ses("failed", "card"), () => runOwn("light"));
await job("darkRun", "dark", DARKS, { state: "running" }, { state: "done", made: 2, skipped: 0 });
await job("skyTestAsDark", "dark", DARKS, { state: "done", made: 2, skipped: 0 }, { state: "done", made: 2, skipped: 0 });
const bench = (state, error) => ({ state, error, id: "BENCH-NPS1_10s_x2_n10_20261220213000" });
await job("skyTestSession", "light", SES, bench("exposing"), bench("done"));
await job("skyTestStackAgain", "restack", SES, bench("stacking"), bench("failed", "space"));
const { longOk } = await import("./ses.js");
out.long = [longOk({ count: 200, exp: 26 }) === true];
const asked = longOk({ count: 201, exp: 26 });
out.long.push(byId("ask").hidden, byId("askText").textContent.startsWith("201 frames"), byId("askText").textContent.includes("0.5 GB"));
byId("askNo").onclick();
out.long.push(await asked);
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found")
class Notify(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.mkdtemp()
        cls.tmp = d
        for f in ("ui.js", "text.js", "pid.js", "jobs.js", "ses.js"):
            shutil.copy(os.path.join(ROOT, "app", f), d)
        for f, names in STUBS.items():
            with open(os.path.join(d, f), "w") as out:
                out.write("".join("export const %s = () => %s;\n" % (n, v) for n, v in names.items()))
        shutil.copytree(os.path.join(ROOT, "app", "lang"), os.path.join(d, "lang"))
        with open(os.path.join(d, "package.json"), "w") as f:
            f.write('{"type":"module"}')
        with open(os.path.join(d, "drive.mjs"), "w") as f:
            f.write(DRIVER)
        run = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True, timeout=60)
        if run.returncode:
            raise AssertionError(run.stderr)
        cls.out = json.loads(run.stdout)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def test_one_box_per_source(self):
        self.assertEqual(self.out["one"], ["a: no -"])
        self.assertEqual(self.out["replaced"], ["a: yes +", "b: x -"])
        self.assertEqual(self.out["cleared"], ["b: x -"])

    def test_long_session_asks_over_200_frames(self):
        self.assertEqual(self.out["long"][:4], [True, False, True, True])
        self.assertFalse(self.out["long"][4] is True)  # Cancel: nothing starts

    def test_three_failures_and_a_success(self):
        self.assertEqual(self.out["three"], ["d: 4 +", "c: 3 -", "b: 2 -", "a: 1 -"])
        self.assertEqual(self.out["newerSuccess"], ["e: 5 +", "c: 3 -", "b: 2 -", "a: 1 -"])
        self.assertEqual(self.out["fourth"], ["e: 5 +", "d: 6 -", "c: 3 -", "b: 2 -"])

    def test_failure_stays_success_leaves(self):
        self.assertEqual(self.out["ms"], [5000])
        self.assertEqual(self.out["leaves"], ["a: 1 -"])
        self.assertEqual(self.out["closed"], [])

    def test_success_time_counts_only_while_visible(self):
        self.assertEqual((self.out["unseen"], self.out["unseenDue"]), (["b: 2 +"], []))
        self.assertEqual((self.out["seen"], self.out["seenDue"]), (["b: 2 +"], [5000]))

    def test_none_while_a_question_is_open(self):
        self.assertEqual((self.out["asking"], self.out["askDue"]), (["hidden"], []))
        self.assertEqual((self.out["answered"], self.out["answeredDue"]), (["b: 2 +", "c: 3 -", "a: 1 -"], [5000]))

    def test_end_of_a_run(self):
        self.assertEqual(self.out["ends"], {
            "never": None,  # neither started here nor seen going
            "askedBefore": None,  # an answer asked for before the start tells of the run before it
            "quick": ["end", None, False],  # over before it was seen going, and said once
            "earlier": [None, True, "end"],  # the last result is still the one before this run
            "stop": ["own", "end", "end"],
            "stopInFlight": "own",
            "cancelRefused": "end",
        })

    def test_own_stop_silences_only_stopped(self):
        self.assertEqual(self.out["sesFailsAfterStop"], ["Imaging session -"])  # the docked STOP does not end a session
        self.assertEqual(self.out["sesOwnStop"], [])
        self.assertEqual(self.out["sesOwnStopCard"], ["Imaging session -"])

    def test_sky_test_is_no_dark_run(self):
        self.assertEqual(self.out["darkRun"], ["Dark frames +"])
        self.assertEqual(self.out["skyTestAsDark"], [])  # listed as "dark", the last dark run's result is not its end
        self.assertEqual(self.out["skyTestSession"], [])  # bench.js says it
        self.assertEqual(self.out["skyTestStackAgain"], ["Stack again -"])


if __name__ == "__main__":
    unittest.main()
