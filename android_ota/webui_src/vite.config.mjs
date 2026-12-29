import { defineConfig } from "vite";
import vue from "@vitejs/plugin-vue";
import path from "node:path";
import { fileURLToPath } from "node:url";

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const outDir = process.env.WEBUI_OUT_DIR
  ? path.resolve(process.env.WEBUI_OUT_DIR)
  : path.resolve(__dirname, "../module_template/webroot/miuix");

export default defineConfig({
  plugins: [vue()],
  define: {
    "process.env.NODE_ENV": JSON.stringify("production"),
    __VUE_OPTIONS_API__: false,
    __VUE_PROD_DEVTOOLS__: false,
    __VUE_PROD_HYDRATION_MISMATCH_DETAILS__: false
  },
  build: {
    outDir,
    emptyOutDir: true,
    cssCodeSplit: false,
    sourcemap: false,
    target: "es2020",
    lib: {
      entry: path.resolve(__dirname, "src/main.js"),
      name: "PablMiuixUi",
      formats: ["iife"],
      fileName: () => "miuix-ui.js"
    },
    rollupOptions: {
      output: {
        assetFileNames: (assetInfo) => {
          const names = assetInfo.names || (assetInfo.name ? [assetInfo.name] : []);
          if (names.some((n) => n.endsWith(".css"))) {
            return "miuix-ui.css";
          }
          return "assets/[name]-[hash][extname]";
        }
      }
    }
  }
});
