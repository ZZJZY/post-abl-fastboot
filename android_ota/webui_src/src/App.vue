<script setup>
import { computed, nextTick, onBeforeUnmount, onMounted, ref, watch } from "vue";
import {
  MiuixTopAppBar,
  MiuixNavigationBar,
  MiuixIcon,
  MiuixIconButton,
  MiuixSnackbarHost,
  showSnackbar
} from "miuix-vue";
import { Update, Settings, Layers, Info, Refresh } from "miuix-vue/icons";
import HomePage from "./components/HomePage.vue";
import UpdatePage from "./components/UpdatePage.vue";
import SettingsPage from "./components/SettingsPage.vue";
import PluginsPage from "./components/PluginsPage.vue";
import DiagPage from "./components/DiagPage.vue";
import ModalsLayer from "./components/ModalsLayer.vue";

const props = defineProps({
  store: { type: Object, required: true },
  bridge: { type: Object, required: true }
});

const snap = computed(() => props.store.snap);
const t = (k, p) => {
  void snap.value.i18nSeq;
  return props.bridge.t(k, p);
};

const activeTab = ref(0);
const focusVbhTick = ref(0);
const lastToastText = ref("");
const bottomNavRef = ref(null);
let bottomNavObserver = null;

function syncBottomNavInset() {
  if (typeof document === "undefined" || !document.body) return;
  const noNav = !!snap.value.pablNotInstalled;
  document.body.classList.toggle("pabl-miuix-no-nav", noNav);
  if (noNav) {
    document.body.style.removeProperty("--pabl-bottom-nav-height");
    return;
  }
  const el = bottomNavRef.value;
  const h = el ? Math.ceil(el.getBoundingClientRect().height) : 0;
  if (h > 0) {
    document.body.style.setProperty("--pabl-bottom-nav-height", `${h}px`);
  } else {
    document.body.style.removeProperty("--pabl-bottom-nav-height");
  }
}

function observeBottomNav() {
  if (bottomNavObserver) {
    bottomNavObserver.disconnect();
    bottomNavObserver = null;
  }
  const el = bottomNavRef.value;
  if (el && typeof ResizeObserver !== "undefined") {
    bottomNavObserver = new ResizeObserver(syncBottomNavInset);
    bottomNavObserver.observe(el);
  }
  syncBottomNavInset();
}

watch(
  [bottomNavRef, () => snap.value.pablNotInstalled, () => snap.value.theme],
  () => {
    nextTick(observeBottomNav);
  },
  { immediate: true }
);

onMounted(() => {
  observeBottomNav();
  if (typeof window !== "undefined") {
    window.addEventListener("resize", syncBottomNavInset);
  }
});

onBeforeUnmount(() => {
  if (bottomNavObserver) {
    bottomNavObserver.disconnect();
    bottomNavObserver = null;
  }
  if (typeof window !== "undefined") {
    window.removeEventListener("resize", syncBottomNavInset);
  }
  if (typeof document !== "undefined" && document.body) {
    document.body.classList.remove("pabl-miuix-no-nav");
    document.body.style.removeProperty("--pabl-bottom-nav-height");
  }
});

const navIcons = [null, Update, Settings, Layers, Info];

const navItems = computed(() => [
  { label: t("nav.home") },
  { label: t("nav.update") },
  { label: t("nav.settings") },
  { label: t("nav.plugins") },
  { label: t("nav.diag") }
]);

const pageTitle = computed(() => {
  if (snap.value.pablNotInstalled || activeTab.value === 0) return t("header.title");
  const keys = ["nav.home", "nav.update", "nav.settings", "nav.plugins", "nav.diag"];
  return t(keys[activeTab.value] || "header.title");
});

watch(
  () => snap.value.pablNotInstalled,
  (missing) => {
    if (missing) activeTab.value = 0;
  },
  { immediate: true }
);

function onSwitchTab(idx) {
  if (snap.value.pablNotInstalled && idx !== 0) return;
  activeTab.value = idx;
  window.scrollTo(0, 0);
}

function onJumpToVbh() {
  if (snap.value.pablNotInstalled) return;
  activeTab.value = 2;
  focusVbhTick.value++;
}

const topRefreshBusy = computed(() => {
  if (snap.value.pablNotInstalled) return !!snap.value.initLoading;
  if (activeTab.value === 3) return !!(snap.value.configLoading || snap.value.pluginToggleBusy);
  if (activeTab.value === 4) return !!snap.value.statusLoading;
  return !!snap.value.initLoading;
});

function onTopRefresh() {
  if (topRefreshBusy.value) return;
  if (snap.value.pablNotInstalled) {
    props.bridge.reloadInfo();
  } else if (activeTab.value === 3) {
    props.bridge.loadConfig();
  } else if (activeTab.value === 4) {
    props.bridge.refreshStatus();
  } else {
    props.bridge.reloadInfo();
  }
}

watch(
  () => snap.value.msg,
  (m) => {
    if (!m || !m.text || snap.value.theme !== "miuix") return;
    if (m.text === lastToastText.value) return;
    lastToastText.value = m.text;
    showSnackbar({
      message: m.text,
      duration: m.cls === "err" ? "long" : "short"
    });
  }
);
</script>

<template>
  <div :class="['pabl-miuix-shell', { 'pabl-miuix-shell--no-nav': snap.pablNotInstalled }]">
    <div class="pabl-miuix-topbar">
      <MiuixTopAppBar :title="pageTitle" :large-title="pageTitle" :large="true">
        <template #actions>
          <MiuixIconButton
            :disabled="topRefreshBusy"
            :aria-label="t('sec1.reloadBtn')"
            @click="onTopRefresh"
          >
            <MiuixIcon :icon="Refresh" :size="22" />
          </MiuixIconButton>
        </template>
      </MiuixTopAppBar>
    </div>

    <main class="pabl-miuix-content">
      <div v-if="snap.envWarnVisible" class="pabl-banner pabl-banner--warn">
        <div class="pabl-banner__body">{{ t("msg.envWarnNoKsu") }}</div>
      </div>

      <div
        v-if="snap.msg && snap.msg.text"
        :class="['pabl-banner', 'pabl-banner--' + (snap.msg.cls || 'info')]"
      >
        <div class="pabl-banner__body">{{ snap.msg.text }}</div>
      </div>

      <HomePage
        v-show="snap.pablNotInstalled || activeTab === 0"
        :snap="snap"
        :bridge="bridge"
        @jump-vbh="onJumpToVbh"
      />
      <template v-if="!snap.pablNotInstalled">
        <UpdatePage v-show="activeTab === 1" :snap="snap" :bridge="bridge" />
        <SettingsPage
          v-show="activeTab === 2"
          :snap="snap"
          :bridge="bridge"
          :focus-vbh-tick="focusVbhTick"
        />
        <PluginsPage v-show="activeTab === 3" :snap="snap" :bridge="bridge" />
        <DiagPage v-show="activeTab === 4" :snap="snap" :bridge="bridge" />
      </template>
    </main>

    <div v-if="!snap.pablNotInstalled" ref="bottomNavRef" class="pabl-bottom-nav-wrap">
      <MiuixNavigationBar
        :model-value="activeTab"
        :items="navItems"
        :show-divider="true"
        @update:model-value="onSwitchTab"
      >
        <template #icon="{ index, selected }">
          <MiuixIcon
            v-if="navIcons[index]"
            :icon="navIcons[index]"
            :size="24"
            :weight="selected ? 'demibold' : 'regular'"
          />
          <MiuixIcon v-else :size="24">
            <svg viewBox="0 0 24 24">
              <path
                d="M12 3.2L3.5 10.4a1 1 0 0 0 .65 1.76H6v7.34A1.5 1.5 0 0 0 7.5 21h3a1 1 0 0 0 1-1v-4.5h1V20a1 1 0 0 0 1 1h3a1.5 1.5 0 0 0 1.5-1.5v-7.34h1.85a1 1 0 0 0 .65-1.76L12 3.2z"
              />
            </svg>
          </MiuixIcon>
        </template>
      </MiuixNavigationBar>
    </div>

    <ModalsLayer :snap="snap" :bridge="bridge" />
    <MiuixSnackbarHost />
  </div>
</template>
