"""pages/store.js (the compare page's optional IndexedDB storage) in node against a small in-memory IndexedDB stand-in
written here (no dependency): the keep switch gates every write, put/list/get/records/remove/clear round trip, a
refused open gives null, no database is made with the switch off (with or without indexedDB.databases). Needs node (skipped without). The dialog and the panel are checked in a browser, not here."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = r"""
const mem = {}; // localStorage
globalThis.localStorage = { getItem: (k) => mem[k] ?? null, setItem: (k, v) => { mem[k] = String(v); }, removeItem: (k) => { delete mem[k]; } };
// A tiny IndexedDB: stores are Maps with an auto key, requests answer on a later tick, a transaction completes once
// its requests are done. `refuse` makes open() fail like private mode.
const data = { files: new Map(), records: new Map() }, seq = { files: 0, records: 0 };
let refuse = false, writes = 0, created = false;
const tick = (fn) => setTimeout(fn, 0);
const request = (fn) => { const r = {}; tick(() => { try { r.result = fn(); r.onsuccess?.(); } catch (e) { r.error = e; r.onerror?.(); } }); return r; };
const idb = {
  databases: async () => (created ? [{ name: "oafe-cmp" }] : []),
  open() {
    const r = {};
    tick(() => {
      if (refuse) { r.error = new Error("denied"); return r.onerror?.(); }
      r.result = { createObjectStore() {}, transaction(names) {
        const tx = { };
        let open = 0;
        const bump = () => { open++; tick(() => { if (--open === 0) tx.oncomplete?.(); }); };
        tx.objectStore = (n) => ({
          add: (v) => { writes++; const id = ++seq[n]; data[n].set(id, { ...v, id }); bump(); return request(() => id); },
          getAll: () => request(() => [...data[n].values()]),
          get: (k) => request(() => data[n].get(k)),
          delete: (k) => { bump(); return request(() => data[n].delete(k)); },
          clear: () => { bump(); return request(() => data[n].clear()); },
        });
        return tx;
      } };
      created = true;
      r.onupgradeneeded?.();
      r.onsuccess?.();
    });
    return r;
  },
};
globalThis.indexedDB = idb;
const S = await import("./store.js");
const blob = (n) => ({ size: n });
const out = {};

out.keepDefault = S.keep();
const dbs = idb.databases;
delete idb.databases;                            // an older Firefox: no databases(), and no flag yet
out.noListNoFlag = [(await S.open(false)) === null, created];
idb.databases = dbs;
let db = await S.open(false);
out.noDbYet = db === null;                      // nothing created while nothing was asked to be kept
db = await S.open();
out.off = [await S.putFile(db, "a.fits", blob(10)), await S.putRecord(db, { label: "x" })];
out.offWrites = writes;
S.setKeep(true);
out.keepOn = S.keep();
const f1 = await S.putFile(db, "m42.fits", blob(100)), f2 = await S.putFile(db, "Moon.JPG", blob(50));
await S.putRecord(db, { label: "M42 · 2026-11-29", kind: "stack" }, f1);
await S.putRecord(db, { label: "loose", kind: "jpeg" });          // a record whose file was not kept
out.ids = [f1, f2, await S.putFile(db, "m42.fits", blob(100)), await S.putFile(db, "m42.fits", blob(101))];
out.list = await S.list(db);
out.reopen = (await S.open(false)) !== null;
delete idb.databases;                            // the flag left by open() stands in for databases()
out.reopenByFlag = (await S.open(false)) !== null;
idb.databases = dbs;
out.getFile = await S.getFile(db, f2);
out.records = (await S.records(db)).map((r) => [r.file, r.rec.label]);
await S.remove(db, f1);                                           // a file takes its record along
out.afterRemoveFile = (await S.list(db)).map((x) => x.name || x.label);
const loose = (await S.list(db)).find((x) => x.id < 0);
await S.remove(db, loose.id);
out.afterRemoveLoose = (await S.list(db)).map((x) => x.name);
await S.putRecord(db, { label: "r" }, f2);
await S.clear(db);
out.afterClear = [(await S.list(db)).length, data.files.size, data.records.size];
S.setKeep(false);
const before = writes;
await S.putFile(db, "b.fits", blob(1));
out.writesWhenOff = writes - before;
refuse = true;
out.refused = await S.open();
out.quota = await S.quota();                                      // no navigator.storage in node
out.persist = await S.askPersist();
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: store.js cannot run")
class StoreTest(unittest.TestCase):
    def test_store(self):
        with tempfile.TemporaryDirectory() as d:
            shutil.copy(os.path.join(ROOT, "pages", "store.js"), os.path.join(d, "store.js"))
            with open(os.path.join(d, "package.json"), "w") as f:
                f.write('{"type":"module"}')
            with open(os.path.join(d, "drive.mjs"), "w") as f:
                f.write(DRIVER)
            r = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True, timeout=60)
        self.assertEqual(r.returncode, 0, r.stderr)
        o = json.loads(r.stdout)
        self.assertFalse(o["keepDefault"])
        self.assertTrue(o["noDbYet"])
        self.assertEqual(o["off"], [0, 0])
        self.assertEqual(o["offWrites"], 0)
        self.assertTrue(o["keepOn"])
        self.assertEqual(o["ids"], [1, 2, 1, 3])  # the same name and size again keeps its id
        self.assertEqual([(x["id"], x["name"], x["kind"], x["bytes"], x["label"]) for x in o["list"]],
                         [(1, "m42.fits", "fits", 100, "M42 · 2026-11-29"), (2, "Moon.JPG", "jpeg", 50, ""),
                          (3, "m42.fits", "fits", 101, ""),
                          (-2, "", "jpeg", 0, "loose")])
        self.assertTrue(o["reopen"])
        self.assertEqual(o["noListNoFlag"], [True, False])  # nothing created with the switch off
        self.assertTrue(o["reopenByFlag"])
        self.assertEqual((o["getFile"]["name"], o["getFile"]["bytes"], o["getFile"]["blob"]), ("Moon.JPG", 50, {"size": 50}))
        self.assertEqual(o["records"], [[1, "M42 · 2026-11-29"], [None, "loose"]])
        self.assertEqual(o["afterRemoveFile"], ["Moon.JPG", "m42.fits", "loose"])
        self.assertEqual(o["afterRemoveLoose"], ["Moon.JPG", "m42.fits"])
        self.assertEqual(o["afterClear"], [0, 0, 0])
        self.assertEqual(o["writesWhenOff"], 0)
        self.assertIsNone(o["refused"])
        self.assertEqual(o["quota"], 0)
        self.assertFalse(o["persist"])


if __name__ == "__main__":
    unittest.main()
