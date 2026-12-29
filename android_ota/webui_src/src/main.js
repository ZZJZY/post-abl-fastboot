import { createApp, reactive } from "vue";
import "miuix-vue/style.css";
import { setThemeMode, useTheme } from "miuix-vue";
import "./styles.css";
import App from "./App.vue";

let mountedApp = null;
let unsubscribe = null;

export function applyColorMode(mode) {
  const m = mode === "light" || mode === "dark" ? mode : "system";
  setThemeMode(m);
  const { theme } = useTheme();
  const isDark = theme.value === "dark";
  if (typeof document !== "undefined" && document.documentElement) {
    document.documentElement.classList.toggle("m-theme-dark", isDark);
    document.documentElement.classList.toggle("m-theme-light", !isDark);
  }
}

export function mount(selector, bridge) {
  if (mountedApp) return true;
  if (!bridge || typeof bridge.getSnapshot !== "function") return false;
  const el = typeof selector === "string" ? document.querySelector(selector) : selector;
  if (!el) return false;

  const store = reactive({
    snap: bridge.getSnapshot()
  });

  unsubscribe = bridge.subscribe((nextSnap) => {
    store.snap = nextSnap;
  });

  const app = createApp(App, {
    store,
    bridge
  });
  app.mount(el);
  mountedApp = app;
  return true;
}

export function unmount() {
  if (unsubscribe) {
    unsubscribe();
    unsubscribe = null;
  }
  if (mountedApp) {
    mountedApp.unmount();
    mountedApp = null;
  }
}
