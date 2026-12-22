// This phone's id for Iris's one-controlling-phone rule (firmware/iris/src/core/Prime.hpp): 16 random lowercase hex
// characters (getRandomValues works on plain HTTP), kept per origin in localStorage. With no storage (a private tab)
// every load is a new phone. Sent as the X-OAC-Id header (ui.js), in /ws?id= (lx.js) and the live view URL (cam.js).
const make = () => [...crypto.getRandomValues(new Uint8Array(8))].map((b) => b.toString(16).padStart(2, "0")).join("");
let id = "";
try {
  id = localStorage.getItem("oac-pid") || "";
} catch (e) {
  /* no storage */
}
if (!/^[0-9a-f]{16}$/.test(id)) {
  id = make();
  try {
    localStorage.setItem("oac-pid", id);
  } catch (e) {
    /* this load only */
  }
}
export const pid = id;
