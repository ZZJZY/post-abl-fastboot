<script setup>
import { computed, ref } from "vue";
import {
  MiuixCard,
  MiuixBasicComponent,
  MiuixArrowPreference,
  MiuixDropdownPreference,
  MiuixButton,
  MiuixDivider,
  MiuixSmallTitle,
  MiuixProgressIndicator
} from "miuix-vue";

const props = defineProps({
  snap: { type: Object, required: true },
  bridge: { type: Object, required: true }
});
const emit = defineEmits(["jump-vbh"]);

const expanded = ref(false);
const t = (k, p) => {
  void props.snap.i18nSeq;
  return props.bridge.t(k, p);
};
const cleanTitle = (s) => String(s || "").replace(/^\s*\d+\.\s*/, "");

const heroInfo = computed(() => {
  const s = props.snap;
  const st = s.state;
  let stateText = t("header.title");
  let tone = "neutral";
  let mark = "\u2713";
  if (s.envWarnVisible) {
    stateText = t("home.heroNoKsu");
    tone = "warn";
    mark = "!";
  } else if (s.pablNotInstalled) {
    stateText = t("home.heroNoPabl");
    tone = "err";
    mark = "!";
  } else if (s.vbhBannerVisible) {
    stateText = t("home.heroVbhWarn");
    tone = "warn";
    mark = "!";
  } else if (st && s.activeSlotHasPabl) {
    stateText = t("home.heroOk");
    tone = "ok";
    mark = "\u2713";
  } else if (st) {
    stateText = t("home.heroNoPabl");
    tone = "err";
    mark = "!";
  }

  const parts = [];
  if (st) {
    const devName = st.effective_device || t("val.unknown");
    const devModel = st.device_model && st.device_model !== devName ? ` (${st.device_model})` : "";
    parts.push(devName + devModel);
    if (st.running_pabl_name) parts.push(`${st.running_pabl_name} (#${st.running_pabl_code})`);
    if (st.module_version) parts.push(`${st.module_version} (#${st.module_version_code})`);
  }
  return {
    stateText,
    sub: parts.length ? parts.join(" · ") : "-",
    tone,
    mark
  };
});

const deviceRows = computed(() => {
  const st = props.snap.state;
  const vbhDiag = props.snap.vbhDiag || { text: "-", cls: "" };
  const devName = st ? st.effective_device || t("val.unknown") : "-";
  const devModel = st && st.device_model && st.device_model !== devName ? ` (${st.device_model})` : "";
  const primaryText = st
    ? (st.primary_boot_os || t("val.unknown")) + (st.oneshot_action === 1 ? " " + t("sec1.oneshotArmedTag") : "")
    : "-";
  const hintState = !st
    ? "-"
    : st.valid
      ? t("sec1.hintStateValid", { active: st.update_active ? t("val.yes") : t("val.no") })
      : st.state === 0
        ? t("sec1.hintStateEmpty")
        : t("sec1.hintStateCorrupt", { error: st.error });

  return [
    { key: "device", label: t("sec1.device"), val: st ? devName + devModel : "-" },
    { key: "mod", label: t("sec1.moduleVersion"), val: st ? `${st.module_version} (#${st.module_version_code})` : "-" },
    { key: "pabl", label: t("sec1.runningPabl"), val: st ? `${st.running_pabl_name} (#${st.running_pabl_code})` : "-" },
    { key: "slot", label: t("sec1.activeSlot"), val: st ? st.active_slot || t("val.unknown") : "-" },
    {
      key: "slots",
      label: t("sec1.pablSlots"),
      val: st
        ? t("sec1.slotsStatus", {
            bootA: st.boot_a_has_pabl ? t("val.yes") : t("val.no"),
            bootB: st.boot_b_has_pabl ? t("val.yes") : t("val.no")
          })
        : "-"
    },
    { key: "vbh", label: t("sec1.vbhStatus"), val: vbhDiag.text, cls: vbhDiag.cls, stacked: true },
    { key: "pinned", label: t("sec1.pinnedPabl"), val: st ? st.pinned_pabl_sha256 || t("val.notSet") : "-", stacked: true },
    { key: "primary", label: t("sec1.primaryBootOs"), val: primaryText },
    { key: "h_state", label: t("sec1.miscState"), val: hintState, stacked: true },
    { key: "h_pabl", label: t("sec1.hintLatestPabl"), val: st && st.valid ? `${st.latest_pabl_name} (#${st.latest_pabl_code})` : "-" },
    { key: "h_dismiss", label: t("sec1.hintDismissedCode"), val: st && st.valid ? `#${st.dismissed_code}` : "-" },
    {
      key: "h_mod",
      label: t("sec1.hintLatestModule"),
      val: st && st.valid && st.latest_mod_name ? `${st.latest_mod_name} (#${st.latest_mod_code})` : "-"
    },
    { key: "h_time", label: t("sec1.checkedTimestamp"), val: st && st.valid ? props.bridge.fmtTime(st.checked_unix_time) : "-" }
  ];
});

const visibleRows = computed(() => {
  if (props.snap.pablNotInstalled) return deviceRows.value.slice(0, 5);
  return expanded.value ? deviceRows.value : deviceRows.value.slice(0, 6);
});

const pablMissingDesc = computed(() => {
  const s = props.snap;
  if (s.anySlotHasPabl) {
    return t("pablMissing.descInactiveOnly", {
      slot: (s.state && s.state.active_slot) || t("val.unknown")
    });
  }
  return t("pablMissing.descNone");
});

const localeDefs = computed(() => [
  { code: "auto", label: t("header.langAuto") },
  ...props.snap.locales.map((l) => ({ code: l.code, label: l.label }))
]);
const localeItems = computed(() => localeDefs.value.map((l) => l.label));
const localeIdx = computed(() => {
  const pref = props.snap.localePref || props.snap.locale || "auto";
  const idx = localeDefs.value.findIndex((l) => l.code === pref);
  return idx >= 0 ? idx : 0;
});
function onLocalePick(idx) {
  const item = localeDefs.value[idx];
  if (item) props.bridge.setLocale(item.code);
}

const themeItems = computed(() => [t("theme.miuix"), t("theme.console")]);
const themeIdx = computed(() => (props.snap.theme === "console" ? 1 : 0));
function onThemePick(idx) {
  const target = idx === 1 ? "console" : "miuix";
  if (target !== props.snap.theme) {
    props.bridge.setUiTheme(target);
  }
}

const colorModeKeys = ["system", "light", "dark"];
const colorModeItems = computed(() => [
  t("theme.colorSystem"),
  t("theme.colorLight"),
  t("theme.colorDark")
]);
const colorModeIdx = computed(() => {
  const idx = colorModeKeys.indexOf(props.snap.colorMode);
  return idx >= 0 ? idx : 0;
});
function onColorModePick(idx) {
  const key = colorModeKeys[idx] || "system";
  props.bridge.setColorMode(key);
}

const rebootHint = computed(() => {
  const s = props.snap;
  if (s.rebooting) return { text: t("sec1.rebooting"), cls: "warn" };
  if (!s.state) return { text: "", cls: "" };
  if (!s.activeSlotHasPabl) return { text: t("sec1.rebootNoPabl"), cls: "err" };
  if (s.state.oneshot_action === 1) return { text: t("sec1.rebootArmed"), cls: "ok" };
  return { text: "", cls: "" };
});

function toneClass(cls) {
  if (cls === "ok") return "pabl-tone-ok";
  if (cls === "warn") return "pabl-tone-warn";
  if (cls === "err") return "pabl-tone-err";
  return "";
}

function toneSummaryColor(cls) {
  if (cls === "ok") return "#1faa59";
  if (cls === "warn") return "#d47600";
  if (cls === "err") return "var(--m-color-error)";
  return undefined;
}
</script>

<template>
  <div class="pabl-page-enter">
    <div :class="['pabl-hero', 'pabl-hero--' + heroInfo.tone]">
      <img class="pabl-hero__logo" :src="'logo.svg'" :alt="t('header.logoAlt')" />
      <div class="pabl-hero__body">
        <div class="pabl-hero__state">{{ heroInfo.stateText }}</div>
        <div class="pabl-hero__sub">{{ heroInfo.sub }}</div>
      </div>
      <div class="pabl-hero__watermark">{{ heroInfo.mark }}</div>
    </div>

    <div v-if="snap.pablNotInstalled" class="pabl-banner pabl-banner--err">
      <div class="pabl-banner__body">
        <div style="font-weight:700;margin-bottom:4px;">{{ t("pablMissing.title") }}</div>
        <div>{{ pablMissingDesc }}</div>
      </div>
    </div>

    <div v-if="!snap.pablNotInstalled && snap.ksuBannerVisible" class="pabl-banner pabl-banner--info">
      <div class="pabl-banner__body">{{ t("banner.ksuNoRestoreNeeded") }}</div>
      <div class="pabl-banner__action">
        <MiuixButton class="pabl-btn-compact" @click="bridge.dismissKsuBanner()">
          {{ t("banner.dismissBtn") }}
        </MiuixButton>
      </div>
    </div>

    <div v-if="!snap.pablNotInstalled && snap.vbhBannerVisible" class="pabl-banner pabl-banner--warn">
      <div class="pabl-banner__body">{{ t("vbh.bannerWarn") }}</div>
      <div class="pabl-banner__action">
        <MiuixButton type="primary" class="pabl-btn-compact" @click="emit('jump-vbh')">
          {{ t("vbh.bannerJumpBtn") }}
        </MiuixButton>
      </div>
    </div>

    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('sec1.title'))" />
    <MiuixCard class="pabl-card-gap">
      <template v-for="(row, idx) in visibleRows" :key="row.key">
        <MiuixBasicComponent
          v-if="row.stacked"
          :title="row.label"
          :summary="row.val"
          :summary-color="toneSummaryColor(row.cls)"
        />
        <MiuixBasicComponent v-else class="pabl-kv-row" :title="row.label">
          <template #end>
            <span :class="['pabl-kv-val', toneClass(row.cls)]">{{ row.val }}</span>
          </template>
        </MiuixBasicComponent>
        <MiuixDivider v-if="idx < visibleRows.length - 1" />
      </template>

      <MiuixDivider />
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:12px;">
        <div v-if="!snap.pablNotInstalled">
          <MiuixButton class="pabl-btn-compact" @click="expanded = !expanded">
            {{ expanded ? t("home.showLess") : t("home.moreInfo") }}
          </MiuixButton>
        </div>

        <div v-if="!snap.pablNotInstalled" class="pabl-btn-row pabl-btn-row--stretch">
          <MiuixButton :disabled="snap.initLoading" @click="bridge.reloadInfo()">
            <MiuixProgressIndicator
              v-if="snap.initLoading"
              type="infinite"
              :size="16"
              style="margin-right:6px;"
            />
            {{ snap.initLoading ? t("sec1.loading") : t("sec1.reloadBtn") }}
          </MiuixButton>
          <MiuixButton
            type="primary"
            :disabled="!snap.state || !snap.activeSlotHasPabl || snap.flashing || snap.rebooting"
            @click="bridge.rebootToPablFb()"
          >
            {{ t("sec1.rebootPablBtn") }}
          </MiuixButton>
        </div>
        <MiuixButton
          v-else
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.initLoading"
          @click="bridge.reloadInfo()"
        >
          <MiuixProgressIndicator
            v-if="snap.initLoading"
            type="infinite"
            :size="16"
            style="margin-right:6px;"
          />
          {{ snap.initLoading ? t("sec1.loading") : t("sec1.reloadBtn") }}
        </MiuixButton>

        <div v-if="!snap.pablNotInstalled && rebootHint.text" :class="['pabl-picker-status', toneClass(rebootHint.cls)]">
          {{ rebootHint.text }}
        </div>
      </div>
    </MiuixCard>

    <template v-if="snap.pablNotInstalled">
      <MiuixSmallTitle class="pabl-small-title" :text="t('settings.appearanceTitle')" />
      <MiuixCard class="pabl-card-gap">
        <MiuixDropdownPreference
          :title="t('header.langLabel').replace(/[:：]\s*$/, '')"
          :model-value="localeIdx"
          :items="localeItems"
          @update:model-value="onLocalePick"
        />
        <MiuixDivider />
        <MiuixDropdownPreference
          :title="t('theme.label').replace(/[:：]\s*$/, '')"
          :model-value="themeIdx"
          :items="themeItems"
          @update:model-value="onThemePick"
        />
        <MiuixDivider />
        <MiuixDropdownPreference
          :title="t('theme.colorModeLabel')"
          :model-value="colorModeIdx"
          :items="colorModeItems"
          @update:model-value="onColorModePick"
        />
        <MiuixDivider />
        <MiuixArrowPreference
          :title="t('footer.openLicenseBtn')"
          :summary="t('footer.licenseSummary')"
          @click="bridge.openLicenseNoticeModal(false)"
        />
      </MiuixCard>
    </template>
  </div>
</template>
