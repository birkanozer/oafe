// The measuring Worker (m21): one FITS stack in, its star measures out, off the page's thread so the docked STOP stays
// live. The Worker runs the page's own inline bundle (see startMeasureWorker; the bundler's last line picks this
// module in a WorkerGlobalScope), so it ships no file of its own.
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

// A Worker from the page's inline bundle text, or null when this page has none (app/index.html run as plain modules)
// or the browser refuses: the caller says "could not measure", never measures on the page's thread.
export function startMeasureWorker() {
  try {
    const text = document.querySelector("script[type=module]")?.textContent;
    if (!text || !text.trim()) return null;
    return new Worker(URL.createObjectURL(new Blob([text], { type: "text/javascript" })));
  } catch {
    return null;
  }
}
