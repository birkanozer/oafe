// All visible text, EN and TR. {0}, {1} are filled by t().
export const TEXT = {
  en: {
    title: "OAE bridge",
    lang: "Türkçe",
    conn: "Connection",
    connUp: "Connected",
    connDown: "Not connected, retrying…",
    connConnecting: "Connecting…",
    mount: "Mount",
    noReply: "no reply from the mount",
    defaultPass: "WiFi password is the default — change it",
    bridge: "Bridge",
    version: "Version",
    mode: "Link",
    modes: ["Off", "Hotspot", "Own WiFi", "Connecting"],
    ip: "Address",
    ssid: "Network",
    mismatch: "This page is version {0}, the bridge firmware is {1}. Update the one that is behind.",
    network: "Network",
    hotspotName: "Phone hotspot name",
    hotspotPass: "Hotspot password (empty for an open hotspot)",
    apPass: "Own WiFi password (8 or more characters)",
    saveHotspot: "Save hotspot",
    saveAp: "Save own WiFi password",
    saved: "Saved. The bridge applies it in a moment; rejoin the WiFi if it drops.",
    invalid: "Not accepted: check the lengths (name 1-32, password empty or 8-63).",
    fail: "Failed ({0}).",
    update: "Update",
    fwFile: "Bridge firmware (.bin)",
    fsFile: "App files (filesystem image)",
    upload: "Upload",
    pick: "Choose a file first.",
    wrongFw: "That is not a bridge firmware image.",
    wrongFs: "That is not an app filesystem image.",
    uploading: "Uploading {0}%",
    done: "Done. The bridge restarts; reconnect in about 15 seconds.",
    netErr: "Upload failed or was refused; the old version keeps running.",
    errors: {
      origin: "refused by the bridge (origin)", size: "wrong file size", type: "wrong kind of file",
      busy: "bridge busy", target: "bad target", partition: "no partition", write: "flash write failed",
      end: "image check failed", invalid: "invalid", store: "could not store", timeout: "bridge timeout",
    },
  },
  tr: {
    title: "OAE köprüsü",
    lang: "English",
    conn: "Bağlantı",
    connUp: "Bağlı",
    connDown: "Bağlı değil, yeniden deneniyor…",
    connConnecting: "Bağlanıyor…",
    mount: "Montür",
    noReply: "montürden yanıt yok",
    defaultPass: "WiFi parolası varsayılan — değiştirin",
    bridge: "Köprü",
    version: "Sürüm",
    mode: "Bağlantı",
    modes: ["Kapalı", "Hotspot", "Kendi WiFi", "Bağlanıyor"],
    ip: "Adres",
    ssid: "Ağ",
    mismatch: "Bu sayfa sürüm {0}, köprü yazılımı {1}. Geride kalanı güncelleyin.",
    network: "Ağ",
    hotspotName: "Telefon hotspot adı",
    hotspotPass: "Hotspot parolası (açık hotspot için boş)",
    apPass: "Kendi WiFi parolası (8 veya daha fazla karakter)",
    saveHotspot: "Hotspotu kaydet",
    saveAp: "Kendi WiFi parolasını kaydet",
    saved: "Kaydedildi. Köprü birazdan uygular; WiFi koparsa yeniden katılın.",
    invalid: "Kabul edilmedi: uzunlukları kontrol edin (ad 1-32, parola boş veya 8-63).",
    fail: "Başarısız ({0}).",
    update: "Güncelleme",
    fwFile: "Köprü yazılımı (.bin)",
    fsFile: "Uygulama dosyaları (dosya sistemi imajı)",
    upload: "Yükle",
    pick: "Önce bir dosya seçin.",
    wrongFw: "Bu bir köprü yazılımı imajı değil.",
    wrongFs: "Bu bir uygulama dosya sistemi imajı değil.",
    uploading: "Yükleniyor %{0}",
    done: "Bitti. Köprü yeniden başlıyor; yaklaşık 15 saniye sonra yeniden bağlanın.",
    netErr: "Yükleme başarısız oldu veya reddedildi; eski sürüm çalışmaya devam ediyor.",
    errors: {
      origin: "köprü reddetti (origin)", size: "dosya boyutu yanlış", type: "dosya türü yanlış",
      busy: "köprü meşgul", target: "hedef hatalı", partition: "bölüm yok", write: "flaş yazma hatası",
      end: "imaj denetimi başarısız", invalid: "geçersiz", store: "kaydedilemedi", timeout: "köprü zaman aşımı",
    },
  },
};

let lang = (navigator.language || "en").toLowerCase().startsWith("tr") ? "tr" : "en";
try {
  const s = localStorage.getItem("oae-lang");
  if (s === "en" || s === "tr") lang = s;
} catch (e) { /* storage blocked: keep the browser language */ }

export const getLang = () => lang;
export function setLang(l) {
  lang = l;
  try { localStorage.setItem("oae-lang", l); } catch (e) { /* not persisted */ }
}
export function t(key, ...args) {
  const v = TEXT[lang][key] ?? TEXT.en[key] ?? key;
  return typeof v === "string" ? v.replace(/\{(\d)\}/g, (m, i) => args[i]) : v;
}
export const errText = (code) => TEXT[lang].errors[code] || code;
