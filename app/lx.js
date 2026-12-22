import { pid } from "./pid.js";

// The LX200 link: WebSocket /ws (wss on HTTPS) on the page's own origin, through Iris's arbiter to Motus.
// The socket carries raw reply bytes, so the page frames them itself by the command's reply shape (Iris's
// core/ReplyShape.cpp, docs/lx200-extensions.md): one reply-bearing command in flight, replies in order. Replies come
// as text frames; binary frames are Iris's status pushes (push.js), which come only after the page asked for them.
const REPLY_MS = 10000; // longer than Iris's own wait (3 s reply cap after a queue of other clients' commands)

const listeners = new Set();
export const link = { up: false };
export const onLink = (fn) => listeners.add(fn);
const pushListeners = new Set();
export const onPush = (fn) => pushListeners.add(fn); // fn(topic, body) for each "<topic> <json>" binary frame
const notify = () => listeners.forEach((fn) => fn(link.up));

// n silent, 1 one character, # text to '#', g :MS ('0' or '1<msg>#'), d :SC ('0' or '1...#...#').
export function shapeOf(cmd) {
  if (/^:(Q|M[ewns]#|MA[LZ]|R[SMCG]#|h[FP]#|F[1-4+\-QFS]#|XS)/.test(cmd)) return "n"; // :XS... sets (:XSQ) are silent
  if (cmd === ":MS#") return "g";
  if (cmd.startsWith(":SC")) return "d";
  if (/^:(S[rdtgGLYH]|MX|MT|h[ZU])/.test(cmd)) return "1";
  return "#"; // :G..., :X..., :CM#
}
// Motion: a STOP drops it from the queue (a release must never be overtaken by its own start) and the bar offers STOP.
const isMotion = (cmd) => /^:(M|h[FPU]|F[+-]|XC[MR])/.test(cmd);

let sock = null, buf = "", timer = 0, backoff = 500, fast = 0;
// Stops that must reach Iris: written at once and again first on every open socket, until the reply to a command
// written after them proves they went out (a dead socket the browser still thinks open takes writes without error).
// Each is written once per socket: on the socket that took it, it is only re-probed (a late rewrite could stop a later run).
const owed = new Map(); // cmd -> {sock: the socket it was written on}
let holdStops = null; // the held run's stops, owed if the socket goes while it is held
const stopListeners = new Set();
export const onStopOwed = (fn) => stopListeners.add(fn);
export const stopPending = () => !link.up && owed.has(":Q#"); // a STOP latched while the link is down
let outbox = []; // {cmd, shape, res} not yet written
let inflight = null; // the reply-bearing command written, waiting for its reply

// The page's own motion: a held run, or a move sent in the last 2 s (the :XU# poll may not show it yet). The STOP bar
// offers STOP at once on it (onMove). Tracking on/off (:MT) and unpark (:hU) are not moves.
let movedAt = 0, actedAt = 0;
// When the page last sent a command that changes the mount's state (moves, :MT, :hU): a pushed :XU# read before it is
// older than what the page knows (app.js drops it), as the page's own poll, queued behind it, never was.
export const lastAct = () => actedAt;
const moveListeners = new Set();
export const onMove = (fn) => moveListeners.add(fn);
export const pageMoving = () => !!holdStops || Date.now() - movedAt < 2000;
const moved = () => moveListeners.forEach((fn) => fn());

// Sends one command; resolves to its reply ("" for a silent one) or null (link down, dropped, no reply).
export function send(cmd) {
  if (!link.up) return Promise.resolve(null);
  const p = new Promise((res) => {
    outbox.push({ cmd, shape: shapeOf(cmd), res });
    pump();
  });
  if (isMotion(cmd)) actedAt = Date.now();
  if (isMotion(cmd) && !/^:(MT|hU)/.test(cmd)) {
    movedAt = Date.now();
    moved();
  }
  return p;
}

// STOP class: written at once, ahead of the page's own queue, whose motion commands are dropped (as Iris does).
// With the link down it is latched and goes out first on the reconnect. False: not written now.
export function stop(cmd = ":Q#") {
  actedAt = Date.now(); // a pushed state read before the STOP no longer repaints the words
  outbox = outbox.filter((c) => (isMotion(c.cmd) ? (c.res(null), false) : true));
  owed.set(cmd, { sock: null });
  flushOwed();
  return link.up;
}

// A held run is going (stops: the commands that end it, e.g. [":Qe#"]; null when released). If the socket drops while
// it is held, they are owed: the first thing after the reconnect.
export function holdActive(stops) {
  holdStops = stops;
  moved();
}

function flushOwed() {
  stopListeners.forEach((fn) => fn());
  if (!link.up) return;
  const fresh = [...owed.values()].filter((o) => o.sock !== sock);
  if (!fresh.length) return;
  for (const [c, o] of owed) if (o.sock !== sock) {
    sock.send(c);
    o.sock = sock;
  }
  prove(sock, fresh);
}
// The reply to a command written after them proves they went out; no reply (a silent Motus) asks again on that socket.
function prove(s, list) {
  send(":XU#").then((r) => {
    if (sock !== s || !link.up) return; // a new socket rewrites them
    if (r === null) return prove(s, list);
    for (const o of list) for (const [c, v] of owed) if (v === o) owed.delete(c);
    stopListeners.forEach((fn) => fn());
  });
}

// A frame that is not an LX200 command (push.js's subscription): written as is, never queued. False: link down.
export function sendRaw(text) {
  if (!link.up) return false;
  sock.send(text);
  return true;
}

function onPushFrame(data) {
  const s = new TextDecoder().decode(data), i = s.indexOf(" ");
  let body;
  try {
    body = JSON.parse(s.slice(i + 1));
  } catch (e) {
    return; // not a push we read
  }
  if (i > 0) pushListeners.forEach((fn) => fn(s.slice(0, i), body));
}

function pump() {
  while (!inflight && outbox.length && link.up) {
    const c = outbox.shift();
    sock.send(c.cmd);
    if (c.shape === "n") c.res("");
    else {
      inflight = c;
      clearTimeout(timer);
      // Iris gives up a reply Motus never sends and drains its late bytes, so dropping it here keeps the
      // framing. ponytail: a reply later than REPLY_MS (a long queue of dead commands) would be read as the next one's.
      timer = setTimeout(() => finish(null, 0), REPLY_MS);
    }
  }
}

function finish(value, used) {
  buf = buf.slice(used);
  const c = inflight;
  inflight = null;
  clearTimeout(timer);
  if (c) c.res(value);
}

function onBytes(s) {
  buf += s;
  while (inflight) {
    const sh = inflight.shape, i = buf.indexOf("#");
    if (!buf.length) return;
    if (sh === "1" || ((sh === "g" || sh === "d") && buf[0] !== "1")) finish(buf[0], 1);
    else if (i < 0) return;
    else if (sh === "d") {
      const j = buf.indexOf("#", i + 1);
      if (j < 0) return;
      finish("1", j + 1);
    } else finish(buf.slice(0, i), i + 1);
    pump();
  }
  buf = ""; // nothing owed: stray bytes
}

function drop() {
  const all = [...(inflight ? [inflight] : []), ...outbox];
  inflight = null;
  outbox = [];
  clearTimeout(timer);
  buf = "";
  all.forEach((c) => c.res(null));
}

export function connect() {
  try {
    sock = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/ws?id=" + pid); // the id: Iris's prime rule (pid.js)
  } catch (e) {
    return retry();
  }
  sock.binaryType = "arraybuffer";
  sock.onopen = () => {
    backoff = 500;
    fast = 0;
    link.up = true;
    buf = "";
    flushOwed(); // before anything else the page sends
    notify();
  };
  sock.onmessage = (ev) => (typeof ev.data === "string" ? onBytes(ev.data) : onPushFrame(ev.data));
  sock.onclose = () => {
    const was = link.up;
    link.up = false;
    // A STOP not yet proven sent (Iris closed this socket, e.g. control moved to another phone): the same :Q# over
    // HTTP at once, not only at the reconnect.
    if (owed.has(":Q#")) fetch("/api/stop", { method: "POST", headers: { "Content-Type": "application/json", "X-OAC-Id": pid }, body: '{"stop":true}' }).catch(() => {});
    if (holdStops) holdStops.forEach((c) => owed.set(c, { sock: null }));
    drop();
    if (was) notify();
    retry();
  };
  sock.onerror = () => sock.close();
}
// The page goes away: Chrome keeps a left page, its socket open, for the Back button, and two of those take both of
// Iris's places, so the page loaded next would wait ~20 s for one. A page brought back connects again (onclose).
export const hangUp = () => sock && sock.close();
function retry() {
  // A stop owed: a few quick tries, then the normal backoff (an Iris that stays down is not hammered).
  if (owed.size && fast < 5) {
    fast++;
    return void setTimeout(connect, 100);
  }
  setTimeout(connect, backoff);
  backoff = Math.min(backoff * 2, 8000);
}
