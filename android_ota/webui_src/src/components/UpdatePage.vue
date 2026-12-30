<script setup>
import { computed } from "vue";
import {
  MiuixCard,
  MiuixBasicComponent,
  MiuixButton,
  MiuixDivider,
  MiuixInput,
  MiuixSmallTitle,
  MiuixText
} from "miuix-vue";

const props = defineProps({
  snap: { type: Object, required: true },
  bridge: { type: Object, required: true }
});

const t = (k, p) => {
  void props.snap.i18nSeq;
  return props.bridge.t(k, p);
};
const cleanTitle = (s) => String(s || "").replace(/^\s*\d+\.\s*/, "");

const remoteInfo = computed(() => {
  const d = props.snap.remoteData;
  if (!d) return null;
  const st = props.snap.state;
  const localMod = st ? Number(st.module_version_code || 0) : 0;
  const localPabl = st ? Number(st.running_pabl_code || 0) : 0;
  const modNew = d.rModCode > localMod;
  const pablNew = d.rPablCode > localPabl;
  return {
    matchedDevice: d.deviceMismatch
      ? t("sec2.deviceUnmatched", { device: d.localDevice || t("val.unknown") })
      : d.matchedDevice || "(legacy)",
    remoteModule: `${d.rModVer} (#${d.rModCode}) — ${modNew ? t("sec2.updateAvailable") : t("sec2.upToDate")}`,
    remotePabl: d.deviceMismatch
      ? t("sec2.deviceUnmatched", { device: d.localDevice || t("val.unknown") })
      : `${d.rPablVer} (#${d.rPablCode}) — ${pablNew ? t("sec2.updateAvailable") : t("sec2.upToDate")}`,
    sha: d.deviceMismatch ? "-" : d.rSha || t("val.notPublished"),
    zipUrl: d.zipUrl,
    imgUrl: d.imgUrl,
    changelog: d.changelog
  };
});

const showOnlineFlash = computed(() => !!props.snap.onlinePablAvailable);
const showLocalFlash = computed(() => !!props.snap.localPablSelected);
const showFlashOptions = computed(() => showOnlineFlash.value || showLocalFlash.value);
const showFlashLog = computed(
  () => showFlashOptions.value || !!props.snap.flashing || !!props.snap.logs.flashDirty
);

const onlineState = computed(() => {
  const s = props.snap;
  if (!showOnlineFlash.value || !s.remotePabl) {
    return { disabled: true, cls: "", hint: "" };
  }
  if (!/^[0-9a-fA-F]{64}$/.test(s.remotePabl.sha256 || "")) {
    return { disabled: true, cls: "err", hint: t("sec3.onlineHintNoSha") };
  }
  return {
    disabled: s.flashing || s.rebooting,
    cls: "ok",
    hint: t("sec3.onlineHintReady", {
      version: s.remotePabl.version,
      code: s.remotePabl.versionCode
    })
  };
});

const pablPickerStatus = computed(() => {
  const p = props.snap.pickers.pabl;
  if (p.mode === "local" && p.localPath) {
    return { text: t("ui.fileLocalPath", { path: p.localPath }), cls: "ok" };
  }
  if (p.mode === "stream" && p.fileName) {
    return { text: t("ui.fileSafStream", { name: p.fileName, size: p.fileSize }), cls: "" };
  }
  return { text: t("ui.fileNone"), cls: "" };
});

const ak3PickerStatus = computed(() => {
  const p = props.snap.pickers.ak3;
  if (!p) return { text: t("ui.fileNone"), cls: "" };
  if (p.mode === "local" && p.localPath) {
    return { text: t("ui.fileLocalPath", { path: p.localPath }), cls: "ok" };
  }
  if (p.mode === "stream" && p.fileName) {
    return { text: t("ui.fileSafStream", { name: p.fileName, size: p.fileSize }), cls: "" };
  }
  return { text: t("ui.fileNone"), cls: "" };
});

const flashLock = computed(() => props.snap.flashing || props.snap.rebooting);

function toneClass(cls) {
  if (cls === "ok") return "pabl-tone-ok";
  if (cls === "warn") return "pabl-tone-warn";
  if (cls === "err") return "pabl-tone-err";
  return "";
}
</script>

<template>
  <div class="pabl-page-enter">
    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('sec2.title'))" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:12px;">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("sec2.manifestUrlLabel") }}
        </MiuixText>
        <MiuixInput
          :model-value="snap.manifestUrl"
          :placeholder="'https://raw.githubusercontent.com/.../update.json'"
          @update:model-value="(v) => bridge.setManifestUrl(v)"
        />
        <div class="pabl-btn-row pabl-btn-row--stretch">
          <MiuixButton :disabled="snap.updateBusy" @click="bridge.saveManifestUrl()">
            {{ t("sec2.saveUrlBtn") }}
          </MiuixButton>
          <MiuixButton type="primary" :disabled="snap.updateBusy" @click="bridge.checkUpdates()">
            {{ t("sec2.checkUpdatesBtn") }}
          </MiuixButton>
        </div>
      </div>

      <template v-if="remoteInfo">
        <MiuixDivider />
        <MiuixBasicComponent class="pabl-kv-row" :title="t('sec2.matchedDevice')">
          <template #end>
            <span class="pabl-kv-val">{{ remoteInfo.matchedDevice }}</span>
          </template>
        </MiuixBasicComponent>
        <MiuixDivider />
        <MiuixBasicComponent :title="t('sec2.remoteModule')" :summary="remoteInfo.remoteModule" />
        <MiuixDivider />
        <MiuixBasicComponent :title="t('sec2.remotePabl')" :summary="remoteInfo.remotePabl" />
        <MiuixDivider />
        <MiuixBasicComponent :title="t('sec2.pablSha256')" :summary="remoteInfo.sha" />
        <MiuixDivider />
        <MiuixBasicComponent class="pabl-kv-row" :title="t('sec2.links')">
          <template #end>
            <div class="pabl-btn-row" style="justify-content:flex-end;">
              <a v-if="remoteInfo.zipUrl" class="pabl-link" :href="remoteInfo.zipUrl" target="_blank" rel="noopener noreferrer">
                {{ t("sec2.linkModuleZip") }}
              </a>
              <a v-if="remoteInfo.imgUrl" class="pabl-link" :href="remoteInfo.imgUrl" target="_blank" rel="noopener noreferrer">
                {{ t("sec2.linkPablImg") }}
              </a>
              <a v-if="remoteInfo.changelog" class="pabl-link" :href="remoteInfo.changelog" target="_blank" rel="noopener noreferrer">
                {{ t("sec2.linkReleases") }}
              </a>
              <span v-if="!remoteInfo.zipUrl && !remoteInfo.imgUrl && !remoteInfo.changelog">-</span>
            </div>
          </template>
        </MiuixBasicComponent>
      </template>
    </MiuixCard>

    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('sec3.title'))" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:14px;">
        <template v-if="showFlashOptions">
          <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
            {{ t("sec3.targetPolicy", { targets: snap.targetSlots }) }}
          </MiuixText>
          <MiuixDivider />
        </template>

        <template v-if="showOnlineFlash">
          <div style="display:flex;flex-direction:column;gap:8px;">
            <MiuixText type="headline2" weight="semibold">{{ t("sec3.onlineTitle") }}</MiuixText>
            <MiuixButton
              type="primary"
              class="pabl-btn-full"
              :disabled="onlineState.disabled"
              @click="bridge.flashOnlinePabl()"
            >
              {{ t("sec3.flashOnlineBtn") }}
            </MiuixButton>
            <div :class="['pabl-picker-status', toneClass(onlineState.cls)]">
              {{ onlineState.hint }}
            </div>
          </div>
          <MiuixDivider />
        </template>

        <div class="pabl-picker-stack">
          <MiuixText type="headline2" weight="semibold">{{ t("sec3.localUnifiedTitle") }}</MiuixText>
          <MiuixInput
            :model-value="snap.pickers.pabl.inputValue"
            :placeholder="t('sec3.localPathPlaceholder')"
            :disabled="flashLock"
            @update:model-value="(v) => bridge.setPickerPath('pabl', v)"
          />
          <div class="pabl-btn-row pabl-btn-row--stretch">
            <MiuixButton class="pabl-btn-compact" :disabled="flashLock" @click="bridge.openFileBrowser('pabl')">
              {{ t("ui.browseDeviceBtn") }}
            </MiuixButton>
            <MiuixButton class="pabl-btn-compact" :disabled="flashLock" @click="bridge.triggerFilePicker('pabl')">
              {{ t("ui.safFileBtn") }}
            </MiuixButton>
          </div>
          <div :class="['pabl-picker-status', toneClass(pablPickerStatus.cls)]">
            {{ pablPickerStatus.text }}
          </div>
          <MiuixButton
            v-if="showLocalFlash"
            type="primary"
            class="pabl-btn-full"
            :disabled="flashLock"
            @click="bridge.flashLocalUnified()"
          >
            {{ t("sec3.flashLocalBtn") }}
          </MiuixButton>
        </div>

        <pre v-if="showFlashLog" class="pabl-pre">{{ snap.logs.flash || t("sec3.flashIdle") }}</pre>
      </div>
    </MiuixCard>

    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('ak3.title'))" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:14px;">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("ak3.desc") }}
        </MiuixText>

        <MiuixDivider />

        <div class="pabl-picker-stack">
          <MiuixText type="headline2" weight="semibold">{{ t("ak3.localTitle") }}</MiuixText>
          <MiuixInput
            :model-value="snap.pickers.ak3 ? snap.pickers.ak3.inputValue : ''"
            :placeholder="t('ak3.pathPlaceholder')"
            :disabled="flashLock"
            @update:model-value="(v) => bridge.setPickerPath('ak3', v)"
          />
          <div class="pabl-btn-row pabl-btn-row--stretch">
            <MiuixButton class="pabl-btn-compact" :disabled="flashLock" @click="bridge.openFileBrowser('ak3')">
              {{ t("ui.browseDeviceBtn") }}
            </MiuixButton>
            <MiuixButton class="pabl-btn-compact" :disabled="flashLock" @click="bridge.triggerFilePicker('ak3')">
              {{ t("ui.safFileBtn") }}
            </MiuixButton>
          </div>
          <div :class="['pabl-picker-status', toneClass(ak3PickerStatus.cls)]">
            {{ ak3PickerStatus.text }}
          </div>
          <MiuixButton
            type="primary"
            class="pabl-btn-full"
            :disabled="flashLock"
            @click="bridge.flashAk3Unified()"
          >
            {{ t("ak3.flashBtn") }}
          </MiuixButton>
        </div>

        <pre class="pabl-pre">{{ (snap.logs && snap.logs.ak3) || t("ak3.idle") }}</pre>
      </div>
    </MiuixCard>
  </div>
</template>
