// The measuring Worker (m21): one FITS stack in, its star measures out, off the page's thread so the docked STOP stays
// live. The Worker runs the page's own inline bundle (see startWorker), so it ships no file of its own.
import { parseFits } from "./fits.js";
import { measureFile } from "./measure.js";

if (typeof WorkerGlobalScope !== "undefined") {
  // { id, buf } (an ArrayBuffer, transferred) -> { id, ok: true, meas, cards } | { id, ok: false, error } (cards: the
  // header, for the sky test's SKYMAG and DATE-OBS)
  self.onmessage = ({ data: { id, buf } }) => {
    try {
      const { cards, image } = parseFits(buf);
      self.postMessage({ id, ok: true, meas: measureFile(cards, image), cards });
    } catch (e) {
      self.postMessage({ id, ok: false, error: String(e?.code ?? e?.message ?? e) });
    }
  };
}

// A Worker running one module ("measwork.js", "catwork.js") of the page's inline bundle text: the bundle's last line
// requires self.oacEntry in a WorkerGlobalScope. null when this page has no bundle (app/index.html run as plain modules) or
// the browser refuses: the caller says so, the work never runs on the page's thread.
export function startWorker(entry) {
  try {
    const text = document.querySelector("script[type=module]")?.textContent;
    if (!text || !text.trim()) return null;
    return new Worker(URL.createObjectURL(new Blob(['self.oacEntry = "' + entry + '";\n', text], { type: "text/javascript" })));
  } catch {
    return null;
  }
}
