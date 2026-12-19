// The compare page's optional storage (m17): images and their records go to this browser's IndexedDB only while the
// "Keep on this device" switch is on; files are stored unchanged. Nothing here sends anything anywhere.
const DB = "oafe-cmp", KEEP = "oafe-cmp-keep", HAS = "oafe-cmp-has"; // HAS: a database was made (no indexedDB.databases)

export const keep = () => { try { return localStorage.getItem(KEEP) === "1"; } catch (e) { return false; } };
export const setKeep = (on) => { try { localStorage.setItem(KEEP, on ? "1" : "0"); } catch (e) { /* not kept */ } };

const done = (r) => new Promise((ok, no) => { r.onsuccess = () => ok(r.result); r.onerror = () => no(r.error); });
const finish = (tx) => new Promise((ok, no) => { tx.oncomplete = () => ok(); tx.onerror = tx.onabort = () => no(tx.error); });

const has = async () => (indexedDB.databases ? (await indexedDB.databases()).some((d) => d.name === DB)
  : (() => { try { return localStorage.getItem(HAS) === "1"; } catch (e) { return false; } })());
// The database, or null when the browser refuses it (private mode) or, with create false, when none exists yet.
export async function open(create = true) {
  try {
    if (!create && !(await has())) return null;
    const req = indexedDB.open(DB, 1);
    req.onupgradeneeded = () => {
      for (const s of ["files", "records"]) req.result.createObjectStore(s, { keyPath: "id", autoIncrement: true });
    };
    const db = await done(req);
    try { localStorage.setItem(HAS, "1"); } catch (e) { /* has() then finds nothing: no dialog, nothing lost */ }
    return db;
  } catch (e) {
    return null;
  }
}

// Writes need the switch: with it off nothing is stored, whatever the caller does. They return the new id, or 0.
async function add(db, store, value) {
  if (!db || !keep()) return 0;
  const tx = db.transaction(store, "readwrite"), id = done(tx.objectStore(store).add(value));
  await finish(tx);
  return id;
}
// The same name and size again (the file opened a second time) is not stored twice: its id comes back.
export async function putFile(db, name, blob) {
  if (!db || !keep()) return 0;
  const same = (await all(db, "files")).find((f) => f.name === name && f.bytes === blob.size);
  return same ? same.id : add(db, "files", { name, kind: /\.jpe?g$/i.test(name) ? "jpeg" : "fits", bytes: blob.size, blob });
}
// A record (a plain object, no site value) of the file `fileId`, or of none when the files were not kept.
export const putRecord = (db, rec, fileId = null) => add(db, "records", { file: fileId, rec });

const all = (db, store) => done(db.transaction(store).objectStore(store).getAll());
// A kept file { id, name, kind, bytes, blob }, or undefined; every kept record { id, file (its file's id or null), rec }.
export const getFile = (db, id) => done(db.transaction("files").objectStore("files").get(id));
export const records = (db) => all(db, "records");
// One entry per kept image: its file (id > 0), or a record whose file was not kept (id < 0, the record's id negated).
export async function list(db) {
  const [files, recs] = [await all(db, "files"), await all(db, "records")];
  const byFile = new Map(recs.filter((r) => r.file).map((r) => [r.file, r]));
  return [
    ...files.map((f) => ({ id: f.id, name: f.name, kind: f.kind, bytes: f.bytes, label: byFile.get(f.id)?.rec?.label ?? "" })),
    ...recs.filter((r) => !r.file).map((r) => ({ id: -r.id, name: "", kind: r.rec?.kind ?? "", bytes: 0, label: r.rec?.label ?? "" })),
  ];
}

export async function remove(db, id) {
  const own = id < 0 ? [] : (await all(db, "records")).filter((r) => r.file === id).map((r) => r.id); // read first: a transaction closes when idle
  const tx = db.transaction(["files", "records"], "readwrite"), recs = tx.objectStore("records");
  if (id < 0) recs.delete(-id);
  else tx.objectStore("files").delete(id);
  own.forEach((k) => recs.delete(k));
  await finish(tx);
}

export async function clear(db) {
  const tx = db.transaction(["files", "records"], "readwrite");
  tx.objectStore("files").clear();
  tx.objectStore("records").clear();
  await finish(tx);
}

// The most this site may use in the browser, in bytes (0 when the browser does not say).
export async function quota() {
  try {
    return (await navigator.storage.estimate()).quota || 0;
  } catch (e) {
    return 0;
  }
}

// Ask the browser not to clear the data (Safari clears script storage after 7 days unused otherwise).
export async function askPersist() {
  try { return !!(await navigator.storage.persist()); } catch (e) { return false; }
}
