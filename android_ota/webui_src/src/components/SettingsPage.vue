<script setup>
import { computed, ref, watch } from "vue";
import {
  MiuixCard,
  MiuixBasicComponent,
  MiuixButton,
  MiuixCheckboxPreference,
  MiuixSwitchPreference,
  MiuixDropdownPreference,
  MiuixArrowPreference,
  MiuixDivider,
  MiuixInput,
  MiuixSmallTitle,
  MiuixText
} from "miuix-vue";

const props = defineProps({
  snap: { type: Object, required: true },
  bridge: { type: Object, required: true },
  focusVbhTick: { type: Number, default: 0 }
});

const t = (k, p) => {
  void props.snap.i18nSeq;
  return props.bridge.t(k, p);
};
const cleanTitle = (s) => String(s || "").replace(/^\s*\d+\.\s*/, "");

const openIb = ref(false);
const openKsuPatch = ref(false);
const openImport = ref(false);
const openVbh = ref(false);
const vbhCardEl = ref(null);

watch(
  () => props.focusVbhTick,
  (val) => {
    if (!val) return;
    openVbh.value = true;
    setTimeout(() => {
      if (vbhCardEl.value && typeof vbhCardEl.value.scrollIntoView === "function") {
        vbhCardEl.value.scrollIntoView({ behavior: "smooth", block: "start" });
      }
    }, 60);
  }
);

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

const bootSplashItems = computed(() => [
  { text: t("splash.optExecuting") },
  {
    text: t("splash.optStateWarn"),
    summary: props.snap.bootSplashSupported
      ? t("splash.warn5s")
      : t("splash.unsupportedPassthrough"),
    disabled: !props.snap.bootSplashSupported
  },
  {
    text: t("splash.optNone"),
    summary: t("splash.warnNone")
  }
]);
const bootSplashIdx = computed(() => {
  const mode = Number(props.snap.bootSplashMode);
  if (mode === 2) return 2;
  if (mode === 1 && props.snap.bootSplashSupported) return 1;
  return 0;
});
const bootSplashSummary = computed(() => {
  if (bootSplashIdx.value === 1) return t("splash.warn5s");
  if (bootSplashIdx.value === 2) return t("splash.warnNone");
  return undefined;
});
function onBootSplashPick(idx) {
  const target = idx === 1 ? 1 : (idx === 2 ? 2 : 0);
  if (!props.snap.bootSplashSupported && target === 1) return;
  if (target !== props.snap.bootSplashMode) {
    props.bridge.setBootSplashMode(target);
  }
}

function onScreenLogToggle(val) {
  const target = !!val;
  if (target !== !!props.snap.screenLogDisplay) {
    props.bridge.setScreenLogDisplay(target);
  }
}

function presetSummary(name) {
  const avail = props.snap.config && props.snap.config.available_presets;
  if (!avail || typeof avail[name] !== "boolean") return "";
  return avail[name] ? t("sec4.presetDetected") : t("sec4.presetMissing");
}

const pinnedDetails = computed(() => {
  const cfg = props.snap.config;
  return cfg && Array.isArray(cfg.pinned_details) ? cfg.pinned_details : [];
});

const drainShadows = computed(() => {
  const cfg = props.snap.config;
  if (!cfg || !Array.isArray(cfg.drain_shadows)) return [];
  return cfg.drain_shadows.filter((d) => d && d.state !== "plugin_managed");
});

function drainStatusMeta(d) {
  const st = d && d.state ? String(d.state) : "";
  if (st === "active") return { text: t("sec4.drainActive"), cls: "pabl-tone-ok" };
  if (st === "ready") return { text: t("sec4.drainReady"), cls: "pabl-tone-warn" };
  if (st === "matches_device") return { text: t("sec4.drainMatches"), cls: "pabl-tone-muted" };
  if (st === "stale_fp") return { text: t("sec4.drainStaleFp"), cls: "pabl-tone-err" };
  return { text: t("sec4.drainInvalid"), cls: "pabl-tone-warn" };
}

const ibStatus = computed(() => {
  const cfg = props.snap.config;
  if (!cfg) return { text: "-", cls: "" };
  if (!cfg.init_boot_exists) return { text: t("sec4.ibNotPresent"), cls: "warn" };
  if (cfg.init_boot_stock_present) {
    return {
      text: t("sec4.ibShadowPresent", {
        slot: cfg.active_slot || "",
        sha: (cfg.init_boot_stock_sha256 || "").slice(0, 16)
      }),
      cls: "ok"
    };
  }
  return {
    text: t("sec4.ibShadowMissing", {
      slot: cfg.active_slot || "",
      ksud: cfg.ksud_available ? t("val.yes") : t("val.no")
    }),
    cls: "warn"
  };
});

const detectedKmiText = computed(() => {
  const cfg = props.snap.config;
  if (!cfg) return "";
  return t("sec4.detectedKmi", {
    kmi: cfg.detected_kmi || t("val.unknown"),
    ksud: cfg.ksud_available ? t("val.yes") : t("val.no")
  });
});

const importTargetDefs = computed(() => [
  { val: "stock_init_boot", label: t("sec4.optStockInitBoot") },
  { val: "pinned_recovery", label: t("sec4.optPinnedRecovery") },
  { val: "stock_recovery", label: t("sec4.optStockRecovery") },
  { val: "stock_abl", label: t("sec4.optStockAbl") },
  { val: "stock_xbl", label: t("sec4.optStockXbl") }
]);
const importTargetIdx = computed(() => {
  const idx = importTargetDefs.value.findIndex((x) => x.val === props.snap.impTarget);
  return idx >= 0 ? idx : 0;
});
function onImportTargetPick(idx) {
  const item = importTargetDefs.value[idx];
  if (item) props.bridge.setImpTarget(item.val);
}

const importSummaryText = computed(() => {
  const cfg = props.snap.config;
  if (!cfg) return "-";
  const pinnedList = Array.isArray(cfg.pinned_partitions) ? cfg.pinned_partitions : [];
  const recPinnedInList = pinnedList.indexOf("recovery") !== -1;
  const ibTxt = cfg.init_boot_stock_present
    ? t("sec4.impIbReady", { sha: (cfg.init_boot_stock_sha256 || "").slice(0, 12) })
    : t("sec4.impMissing");
  const recPinTxt = cfg.recovery_pinned_present
    ? t("sec4.impRecPinnedReady", {
        sha: (cfg.recovery_pinned_sha256 || "").slice(0, 12),
        note: recPinnedInList ? "" : t("sec4.impRecUncheckedNote")
      })
    : t("sec4.impNotImported");
  const recStkTxt = cfg.recovery_stock_present
    ? t("sec4.impRecStockReady", { sha: (cfg.recovery_stock_sha256 || "").slice(0, 12) })
    : t("sec4.impMissing");
  return t("sec4.impSummary", {
    slot: cfg.active_slot || "",
    ib: ibTxt,
    recPin: recPinTxt,
    recStk: recStkTxt
  });
});

const impPickerStatus = computed(() => {
  const p = props.snap.pickers.imp;
  if (p.mode === "local" && p.localPath) {
    return { text: t("ui.fileLocalPath", { path: p.localPath }), cls: "ok" };
  }
  if (p.mode === "stream" && p.fileName) {
    return { text: t("ui.fileSafStream", { name: p.fileName, size: p.fileSize }), cls: "" };
  }
  return { text: t("ui.fileNone"), cls: "" };
});

const vbhView = computed(() => {
  const v = props.snap.vbh;
  const diag = props.snap.vbhDiag || { text: "-", cls: "" };
  const lock = props.snap.vbhBusy || props.snap.vbhChecking || props.snap.flashing || props.snap.rebooting;
  if (!v || v.unsupported) {
    return {
      diag,
      rotKey: "-",
      osSpl: "-",
      liveDigest: "-",
      liveCls: "",
      preview: "-",
      backup: "-",
      canRebuild: false,
      canRestore: false,
      showReboot: false,
      lock
    };
  }
  const hasLive = !!(v.live_digest && /[1-9a-fA-F]/.test(v.live_digest));
  return {
    diag,
    rotKey: v.rot_locked
      ? t("vbh.rotKeyFmt", {
          source: v.oem_pk_source || "-",
          len: v.oem_pk_len || 0,
          sha: (v.oem_pk_sha256 || "").slice(0, 16)
        })
      : "-",
    osSpl: v.os_version || v.security_patch ? `${v.os_version || "-"} / ${v.security_patch || "-"}` : "-",
    liveDigest: hasLive ? v.live_digest : t("vbh.liveEmpty"),
    liveCls: hasLive ? "ok" : v.eligible ? "warn" : "",
    preview:
      v.eligible && v.cmdline_digest
        ? t("vbh.previewFmt", {
            sha: v.cmdline_digest,
            slices: v.slice_count || 1,
            size: v.total_vbmeta_size || 0
          })
        : "-",
    backup: v.backup_available
      ? t("vbh.backupReadyFmt", { sha: (v.backup_orig_sha256 || "").slice(0, 16) })
      : t("vbh.backupNone"),
    canRebuild: !!(v.eligible && (v.needs_rebuild || v.already_synthesized)),
    canRestore: !!(v.eligible && v.backup_available),
    showReboot: !!v.reboot_pending,
    lock
  };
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
    </MiuixCard>

    <MiuixSmallTitle class="pabl-small-title" :text="t('splash.title')" />
    <MiuixCard class="pabl-card-gap">
      <MiuixDropdownPreference
        :title="t('splash.modeLabel')"
        :summary="bootSplashSummary"
        :model-value="bootSplashIdx"
        :items="bootSplashItems"
        :disabled="snap.bootSplashBusy"
        @update:model-value="onBootSplashPick"
      />
      <MiuixDivider />
      <MiuixSwitchPreference
        :title="t('earlyLog.label')"
        :summary="t('earlyLog.desc')"
        :model-value="snap.screenLogDisplay"
        :disabled="snap.screenLogBusy"
        @update:model-value="onScreenLogToggle"
      />
    </MiuixCard>

    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('sec4.title'))" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="padding-bottom:6px;">
        <MiuixText type="headline2" weight="semibold">{{ t("sec4.pinTitle") }}</MiuixText>
      </div>

      <MiuixCheckboxPreference
        title="abl"
        :summary="presetSummary('abl')"
        :model-value="snap.policyForm.pinAbl"
        @update:model-value="(v) => bridge.setPolicyField('pinAbl', v)"
      />
      <MiuixDivider />
      <MiuixCheckboxPreference
        title="xbl"
        :summary="presetSummary('xbl')"
        :model-value="snap.policyForm.pinXbl"
        @update:model-value="(v) => bridge.setPolicyField('pinXbl', v)"
      />
      <MiuixDivider />
      <MiuixCheckboxPreference
        title="recovery"
        :summary="presetSummary('recovery')"
        :model-value="snap.policyForm.pinRecovery"
        @update:model-value="(v) => bridge.setPolicyField('pinRecovery', v)"
      />

      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:10px;">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("sec4.pinCustomLabel") }}
        </MiuixText>
        <MiuixInput
          :model-value="snap.policyForm.pinnedExtra"
          placeholder="vendor_boot,dtbo"
          @update:model-value="(v) => bridge.setPolicyField('pinnedExtra', v)"
        />
        <MiuixText type="footnote1" color="var(--m-color-on-surface-variant-summary)">
          {{ t("sec4.pinHint") }}
        </MiuixText>

        <div class="pabl-table-wrap">
          <table class="pabl-table">
            <thead>
              <tr>
                <th>{{ t("sec4.colPart") }}</th>
                <th>{{ t("sec4.colPinned") }}</th>
                <th>{{ t("sec4.colStock") }}</th>
                <th>{{ t("sec4.colDevice") }}</th>
              </tr>
            </thead>
            <tbody>
              <tr v-if="!pinnedDetails.length && !drainShadows.length">
                <td colspan="4" class="pabl-tone-muted">{{ snap.config ? t("val.none") : "-" }}</td>
              </tr>
              <tr v-for="d in pinnedDetails" :key="d.name">
                <td><span class="pabl-code">{{ d.name || "-" }}</span></td>
                <td :class="d.pinned_ok ? 'pabl-tone-ok' : 'pabl-tone-err'">
                  {{ d.pinned_ok ? t("sec4.statusOkShort", { sha: (d.pinned_sha256 || "").slice(0, 12) }) : t("sec4.statusMissing") }}
                </td>
                <td :class="d.stock_clean ? 'pabl-tone-ok' : 'pabl-tone-warn'">
                  {{ d.stock_reason || (d.stock_ok ? t("val.yes") : t("sec4.statusMissing")) }}
                </td>
                <td :class="d.part_exists ? 'pabl-tone-ok' : 'pabl-tone-err'">
                  {{ d.part_exists ? t("sec4.partPresent") : t("sec4.partAbsent") }}
                </td>
              </tr>
              <tr v-for="d in drainShadows" :key="'drain-' + d.name">
                <td><span class="pabl-code">{{ d.name || "-" }}</span></td>
                <td :class="drainStatusMeta(d).cls">
                  {{ drainStatusMeta(d).text }}
                </td>
                <td :class="d.stock_clean ? 'pabl-tone-ok' : (d.fp_mismatch ? 'pabl-tone-err' : 'pabl-tone-warn')">
                  {{ d.stock_reason || (d.stock_ok ? t("val.yes") : t("sec4.statusMissing")) }}
                </td>
                <td :class="d.part_exists ? 'pabl-tone-ok' : 'pabl-tone-err'">
                  {{ d.part_exists ? t("sec4.partPresent") : t("sec4.partAbsent") }}
                </td>
              </tr>
            </tbody>
          </table>
        </div>

        <MiuixButton
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.policyBusy"
          @click="bridge.capturePinnedNow()"
        >
          {{ t("sec4.capturePinnedBtn") }}
        </MiuixButton>
      </div>

      <MiuixDivider />

      <MiuixArrowPreference
        :title="t('sec4.ibRestoreTitle').replace(/[:：]\s*$/, '')"
        :summary="ibStatus.text"
        @click="openIb = !openIb"
      />
      <div v-if="openIb" class="pabl-fold-body">
        <MiuixSwitchPreference
          :title="t('sec4.ibRestoreCheck')"
          :model-value="snap.policyForm.ksudRestoreIb"
          @update:model-value="(v) => bridge.setPolicyField('ksudRestoreIb', v)"
        />
        <div :class="['pabl-picker-status', toneClass(ibStatus.cls)]" style="margin:6px 0 10px;">
          {{ ibStatus.text }}
        </div>
        <MiuixButton
          class="pabl-btn-full"
          :disabled="snap.policyBusy"
          @click="bridge.restoreInitBootNow()"
        >
          {{ t("sec4.ibRestoreBtn") }}
        </MiuixButton>
      </div>

      <MiuixDivider />

      <MiuixArrowPreference
        :title="t('sec4.ksudPatchTitle').replace(/[:：]\s*$/, '')"
        :summary="detectedKmiText || snap.policyForm.ksudKmi"
        @click="openKsuPatch = !openKsuPatch"
      />
      <div v-if="openKsuPatch" class="pabl-fold-body" style="display:flex;flex-direction:column;gap:10px;">
        <MiuixSwitchPreference
          :title="t('sec4.ksudPatchCheck')"
          :model-value="snap.policyForm.ksudPatchOta"
          @update:model-value="(v) => bridge.setPolicyField('ksudPatchOta', v)"
        />
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("sec4.ksudKmiLabel") }}
        </MiuixText>
        <MiuixInput
          :model-value="snap.policyForm.ksudKmi"
          placeholder="auto"
          @update:model-value="(v) => bridge.setPolicyField('ksudKmi', v)"
        />
        <MiuixText v-if="detectedKmiText" type="footnote1" color="var(--m-color-on-surface-variant-summary)">
          {{ detectedKmiText }}
        </MiuixText>
      </div>

      <MiuixDivider />

      <MiuixArrowPreference
        :title="t('sec4.importTitle').replace(/[:：]\s*$/, '')"
        :summary="importSummaryText"
        @click="openImport = !openImport"
      />
      <div v-if="openImport" class="pabl-fold-body" style="display:flex;flex-direction:column;gap:10px;">
        <MiuixText type="footnote1" color="var(--m-color-on-surface-variant-summary)">
          {{ importSummaryText }}
        </MiuixText>
        <MiuixDropdownPreference
          :title="t('sec4.importTargetLabel').replace(/[:：]\s*$/, '')"
          :model-value="importTargetIdx"
          :items="importTargetDefs.map((x) => x.label)"
          @update:model-value="onImportTargetPick"
        />
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("sec4.importUnifiedTitle") }}
        </MiuixText>
        <MiuixInput
          :model-value="snap.pickers.imp.inputValue"
          :placeholder="t('sec4.importPathPlaceholder')"
          :disabled="snap.policyBusy"
          @update:model-value="(v) => bridge.setPickerPath('imp', v)"
        />
        <div class="pabl-btn-row pabl-btn-row--stretch">
          <MiuixButton class="pabl-btn-compact" :disabled="snap.policyBusy" @click="bridge.openFileBrowser('imp')">
            {{ t("ui.browseDeviceBtn") }}
          </MiuixButton>
          <MiuixButton class="pabl-btn-compact" :disabled="snap.policyBusy" @click="bridge.triggerFilePicker('imp')">
            {{ t("ui.safFileBtn") }}
          </MiuixButton>
        </div>
        <div :class="['pabl-picker-status', toneClass(impPickerStatus.cls)]">
          {{ impPickerStatus.text }}
        </div>
        <MiuixButton
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.policyBusy"
          @click="bridge.importImageUnified()"
        >
          {{ t("sec4.importApplyBtn") }}
        </MiuixButton>
        <pre class="pabl-pre">{{ snap.logs.imp || t("sec4.importIdle") }}</pre>
      </div>

      <MiuixDivider />
      <div class="pabl-card-pad">
        <MiuixButton
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.policyBusy"
          @click="bridge.savePolicyConfig()"
        >
          {{ t("sec4.saveApplyBtn") }}
        </MiuixButton>
      </div>
    </MiuixCard>

    <div ref="vbhCardEl">
      <MiuixSmallTitle class="pabl-small-title" :text="t('vbh.title')" />
      <MiuixCard class="pabl-card-gap">
        <MiuixArrowPreference
          :title="t('vbh.rowStatus')"
          :summary="vbhView.diag.text"
          @click="openVbh = !openVbh"
        />
        <div v-if="openVbh || snap.vbhBannerVisible" class="pabl-fold-body" style="padding-top:8px;">
          <MiuixText type="footnote1" color="var(--m-color-on-surface-variant-summary)">
            {{ t("vbh.desc") }}
          </MiuixText>
          <MiuixDivider style="margin:10px 0 2px;" />
          <MiuixBasicComponent
            :title="t('vbh.rowStatus')"
            :summary="vbhView.diag.text"
            :summary-color="toneSummaryColor(vbhView.diag.cls)"
          />
          <MiuixDivider />
          <MiuixBasicComponent :title="t('vbh.rowRotKey')" :summary="vbhView.rotKey" />
          <MiuixDivider />
          <MiuixBasicComponent class="pabl-kv-row" :title="t('vbh.rowOsSpl')">
            <template #end>
              <span class="pabl-kv-val">{{ vbhView.osSpl }}</span>
            </template>
          </MiuixBasicComponent>
          <MiuixDivider />
          <MiuixBasicComponent :title="t('vbh.rowLiveDigest')" :summary="vbhView.liveDigest" />
          <MiuixDivider />
          <MiuixBasicComponent :title="t('vbh.rowPreview')" :summary="vbhView.preview" />
          <MiuixDivider />
          <MiuixBasicComponent :title="t('vbh.rowBackup')" :summary="vbhView.backup" />
          <MiuixDivider style="margin-bottom:12px;" />

          <div class="pabl-btn-row pabl-btn-row--stretch">
            <MiuixButton
              type="primary"
              :disabled="vbhView.lock || !vbhView.canRebuild"
              @click="bridge.rebuildVbhOneShot()"
            >
              {{ t("vbh.rebuildBtn") }}
            </MiuixButton>
            <MiuixButton
              :disabled="vbhView.lock || !vbhView.canRestore"
              @click="bridge.restoreVbhOriginal()"
            >
              {{ t("vbh.restoreBtn") }}
            </MiuixButton>
            <MiuixButton
              v-if="vbhView.showReboot"
              type="primary"
              :disabled="vbhView.lock"
              @click="bridge.rebootSystemForVbh()"
            >
              {{ t("vbh.rebootSysBtn") }}
            </MiuixButton>
            <MiuixButton :disabled="vbhView.lock" @click="bridge.loadVbhStatus(true)">
              {{ t("vbh.refreshBtn") }}
            </MiuixButton>
          </div>
        </div>
      </MiuixCard>
    </div>
  </div>
</template>
