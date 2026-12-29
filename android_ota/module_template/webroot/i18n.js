(function (global) {
  "use strict";

  var STORAGE_KEY = "pabl_webui_lang";
  var DEFAULT_LOCALE = "en";
  var AUTO_PREF = "auto";
  var LOCALES = [
    { code: "en", label: "English", file: "locales/en.js" },
    { code: "zh-CN", label: "简体中文", file: "locales/zh-CN.js" }
  ];

  var packs = {};
  var loading = {};
  var currentLocale = DEFAULT_LOCALE;
  var currentPref = AUTO_PREF;
  var loadSeq = 0;
  var listeners = [];
  var selectEl = null;

  function findLocaleMeta(code) {
    for (var i = 0; i < LOCALES.length; i++) {
      if (LOCALES[i].code === code) return LOCALES[i];
    }
    return null;
  }

  function normalizeLocale(raw) {
    if (!raw || typeof raw !== "string") return null;
    var norm = raw.trim().toLowerCase().replace(/_/g, "-");
    if (!norm) return null;
    for (var i = 0; i < LOCALES.length; i++) {
      if (LOCALES[i].code.toLowerCase() === norm) {
        return LOCALES[i].code;
      }
    }
    if (norm === "zh" || norm.indexOf("zh-") === 0) return "zh-CN";
    if (norm === "en" || norm.indexOf("en-") === 0) return "en";
    return null;
  }

  function normalizePref(raw) {
    if (!raw || typeof raw !== "string") return null;
    var norm = raw.trim().toLowerCase().replace(/_/g, "-");
    if (!norm) return null;
    if (norm === AUTO_PREF) return AUTO_PREF;
    return normalizeLocale(norm);
  }

  function toBackendLocale(pref) {
    var p = normalizePref(pref);
    if (!p || p === AUTO_PREF) return AUTO_PREF;
    if (p === "en") return "en-US";
    return p;
  }

  function fromBackendLocale(raw) {
    if (!raw || typeof raw !== "string") return null;
    var norm = raw.trim().toLowerCase().replace(/_/g, "-");
    if (!norm || norm === AUTO_PREF) return AUTO_PREF;
    return normalizeLocale(norm) || DEFAULT_LOCALE;
  }

  function readQueryLang() {
    try {
      var search = global.location && global.location.search ? global.location.search : "";
      if (!search) return null;
      if (typeof URLSearchParams === "function") {
        return new URLSearchParams(search).get("lang");
      }
      var m = /[?&]lang=([^&#]+)/i.exec(search);
      return m ? decodeURIComponent(m[1].replace(/\+/g, " ")) : null;
    } catch (_) {
      return null;
    }
  }

  function hasQueryLang() {
    return !!normalizePref(readQueryLang());
  }

  function readStoredPref() {
    try {
      return global.localStorage ? global.localStorage.getItem(STORAGE_KEY) : null;
    } catch (_) {
      return null;
    }
  }

  function writeStoredPref(pref) {
    try {
      if (global.localStorage) {
        global.localStorage.setItem(STORAGE_KEY, pref);
      }
    } catch (_) {}
  }

  function detectSystemLocale() {
    var nav = global.navigator || {};
    var langs = nav.languages;
    if (langs && langs.length) {
      for (var i = 0; i < langs.length; i++) {
        var matched = normalizeLocale(langs[i]);
        if (matched) return matched;
      }
    }
    var single = normalizeLocale(nav.language || nav.userLanguage);
    if (single) return single;
    return DEFAULT_LOCALE;
  }

  function detectInitialPref() {
    var fromQuery = normalizePref(readQueryLang());
    if (fromQuery) return fromQuery;

    var fromStorage = normalizePref(readStoredPref());
    if (fromStorage) return fromStorage;

    return AUTO_PREF;
  }

  function detectInitialLocale() {
    var pref = detectInitialPref();
    if (pref === AUTO_PREF) return detectSystemLocale();
    return pref;
  }

  function register(code, messages) {
    packs[code] = messages || {};
  }

  function loadPack(code) {
    var meta = findLocaleMeta(code);
    if (!meta) {
      return Promise.reject(new Error("Unsupported locale: " + code));
    }
    if (packs[code]) {
      return Promise.resolve(packs[code]);
    }
    if (loading[code]) {
      return loading[code];
    }

    loading[code] = new Promise(function (resolve, reject) {
      var doc = global.document;
      var parent = doc.head || doc.documentElement;
      var script = doc.createElement("script");
      script.async = true;
      script.src = meta.file;

      function cleanup() {
        script.onload = null;
        script.onerror = null;
        delete loading[code];
      }

      script.onload = function () {
        cleanup();
        if (packs[code]) {
          resolve(packs[code]);
        } else {
          if (script.parentNode) script.parentNode.removeChild(script);
          reject(new Error("Locale pack did not register: " + code));
        }
      };

      script.onerror = function () {
        cleanup();
        if (script.parentNode) script.parentNode.removeChild(script);
        reject(new Error("Failed to load locale script: " + meta.file));
      };

      parent.appendChild(script);
    });

    return loading[code];
  }

  function t(key, params) {
    var curPack = packs[currentLocale];
    var defPack = packs[DEFAULT_LOCALE];
    var str;
    if (curPack && Object.prototype.hasOwnProperty.call(curPack, key)) {
      str = curPack[key];
    } else if (defPack && Object.prototype.hasOwnProperty.call(defPack, key)) {
      str = defPack[key];
    } else {
      str = key;
    }
    if (!params) return str;
    return String(str).replace(/\{([a-zA-Z0-9_]+)\}/g, function (match, name) {
      if (Object.prototype.hasOwnProperty.call(params, name) &&
          params[name] !== undefined && params[name] !== null) {
        return String(params[name]);
      }
      return match;
    });
  }

  function syncSelectOptions() {
    if (!selectEl) return;
    var autoOpt = selectEl.querySelector('option[value="auto"]');
    if (autoOpt) {
      autoOpt.textContent = t("header.langAuto");
    }
    if (selectEl.value !== currentPref) {
      selectEl.value = currentPref;
    }
  }

  function applyToDom(root) {
    var doc = global.document;
    var scope = root || doc;
    if (!root || root === doc) {
      doc.title = t("page.title");
    }

    var textNodes = scope.querySelectorAll("[data-i18n]");
    for (var i = 0; i < textNodes.length; i++) {
      textNodes[i].textContent = t(textNodes[i].getAttribute("data-i18n"));
    }

    var placeholderNodes = scope.querySelectorAll("[data-i18n-placeholder]");
    for (var j = 0; j < placeholderNodes.length; j++) {
      placeholderNodes[j].setAttribute("placeholder", t(placeholderNodes[j].getAttribute("data-i18n-placeholder")));
    }

    var titleNodes = scope.querySelectorAll("[data-i18n-title]");
    for (var k = 0; k < titleNodes.length; k++) {
      titleNodes[k].setAttribute("title", t(titleNodes[k].getAttribute("data-i18n-title")));
    }

    var ariaNodes = scope.querySelectorAll("[data-i18n-aria-label]");
    for (var m = 0; m < ariaNodes.length; m++) {
      ariaNodes[m].setAttribute("aria-label", t(ariaNodes[m].getAttribute("data-i18n-aria-label")));
    }

    var altNodes = scope.querySelectorAll("[data-i18n-alt]");
    for (var n = 0; n < altNodes.length; n++) {
      altNodes[n].setAttribute("alt", t(altNodes[n].getAttribute("data-i18n-alt")));
    }
  }

  function notifyListeners(options) {
    for (var i = 0; i < listeners.length; i++) {
      try {
        listeners[i](currentLocale, currentPref, options || {});
      } catch (e) {
        if (global.console && typeof global.console.error === "function") {
          global.console.error("PablI18n listener error:", e);
        }
      }
    }
  }

  function setLocale(code, options) {
    var opts = options || {};
    var pref = normalizePref(code) || AUTO_PREF;
    var target;
    if (pref === AUTO_PREF) {
      target = normalizeLocale(opts.autoFallbackLocale) || detectSystemLocale();
    } else {
      target = pref;
    }

    var seq = ++loadSeq;
    var jobs = [loadPack(DEFAULT_LOCALE).catch(function () { return null; })];
    if (target !== DEFAULT_LOCALE) {
      jobs.push(
        loadPack(target).then(
          function () { return target; },
          function (err) {
            if (global.console && typeof global.console.warn === "function") {
              global.console.warn("Falling back to " + DEFAULT_LOCALE + ":", err);
            }
            return DEFAULT_LOCALE;
          }
        )
      );
    }

    return Promise.all(jobs).then(function (results) {
      if (seq !== loadSeq) return currentLocale;
      var resolved = (target !== DEFAULT_LOCALE && results[1]) ? results[1] : DEFAULT_LOCALE;
      currentPref = pref;
      currentLocale = resolved;

      if (opts.persist !== false) {
        writeStoredPref(currentPref);
      }
      if (global.document && global.document.documentElement) {
        global.document.documentElement.lang = currentLocale;
      }
      syncSelectOptions();
      applyToDom();
      notifyListeners(opts);
      return currentLocale;
    });
  }

  function init(el) {
    selectEl = el || null;
    if (selectEl) {
      selectEl.innerHTML = "";
      var autoOpt = global.document.createElement("option");
      autoOpt.value = AUTO_PREF;
      autoOpt.textContent = "Follow System";
      selectEl.appendChild(autoOpt);
      for (var i = 0; i < LOCALES.length; i++) {
        var opt = global.document.createElement("option");
        opt.value = LOCALES[i].code;
        opt.textContent = LOCALES[i].label;
        selectEl.appendChild(opt);
      }
      selectEl.addEventListener("change", function () {
        setLocale(selectEl.value, { persist: true, syncBackend: true });
      });
    }
    return setLocale(detectInitialPref(), { persist: false, syncBackend: false });
  }

  function onChange(fn) {
    if (typeof fn === "function") {
      listeners.push(fn);
    }
  }

  function getSupportedLocales() {
    return LOCALES.slice();
  }

  function getLocale() {
    return currentLocale;
  }

  function getLocalePref() {
    return currentPref;
  }

  global.PablI18n = {
    getSupportedLocales: getSupportedLocales,
    getLocale: getLocale,
    getLocalePref: getLocalePref,
    normalizeLocale: normalizeLocale,
    normalizePref: normalizePref,
    toBackendLocale: toBackendLocale,
    fromBackendLocale: fromBackendLocale,
    hasQueryLang: hasQueryLang,
    detectInitialLocale: detectInitialLocale,
    detectInitialPref: detectInitialPref,
    register: register,
    loadPack: loadPack,
    setLocale: setLocale,
    init: init,
    onChange: onChange,
    t: t,
    applyToDom: applyToDom
  };
})(window);
