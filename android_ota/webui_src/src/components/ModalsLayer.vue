<script setup>
import { computed, reactive, ref, watch } from "vue";
import {
  MiuixDialog,
  MiuixBottomSheet,
  MiuixButton,
  MiuixBasicComponent,
  MiuixDivider,
  MiuixIcon,
  MiuixInput,
  MiuixSwitch,
  MiuixSwitchPreference,
  MiuixDropdownPreference,
  MiuixProgressIndicator,
  MiuixText
} from "miuix-vue";
import { Folder, File as FileIcon } from "miuix-vue/icons";

const props = defineProps({
  snap: { type: Object, required: true },
  bridge: { type: Object, required: true }
});

const t = (k, p) => {
  void props.snap.i18nSeq;
  return props.bridge.t(k, p);
};

/* --- License Dialog --- */
const licenseOpen = computed({
  get: () => props.snap.theme === "miuix" && props.snap.license.open,
  set: (v) => {
    if (!v && !props.snap.license.mandatory && props.snap.license.remaining <= 0) {
      props.bridge.closeLicenseNoticeModal();
    }
  }
});

/* --- Plugin Config / WebUI BottomSheet --- */
const pluginOpen = computed({
  get: () => props.snap.theme === "miuix" && props.snap.pluginModal.open,
  set: (v) => {
    if (!v) props.bridge.closePluginModal();
  }
});

const pluginFormState = reactive({});
const pluginIframeRef = ref(null);

watch(
  () => [props.snap.pluginModal.open, props.snap.pluginModal.pluginId, props.snap.pluginModal.schema, props.snap.pluginModal.values],
  () => {
    Object.keys(pluginFormState).forEach((k) => delete pluginFormState[k]);
    const pm = props.snap.pluginModal;
    const fields = pm.schema && Array.isArray(pm.schema.fields) ? pm.schema.fields : [];
    const vals = pm.values || {};
    for (const f of fields) {
      if (!f || !f.key) continue;
      const k = String(f.key);
      const cur = typeof vals[k] !== "undefined" ? String(vals[k]) : typeof f.default !== "undefined" ? String(f.default) : "";
      pluginFormState[k] = f.type === "bool" ? cur === "1" || cur === "true" : cur;
    }
  },
  { immediate: true }
);

watch(pluginIframeRef, (el) => {
  props.bridge.registerPluginIframe(el);
});

const pluginTitle = computed(() => {
  const pm = props.snap.pluginModal;
  if (pm.schema && pm.schema.title) return pm.schema.title;
  return (pm.pluginObj && pm.pluginObj.name) || pm.pluginId || "-";
});

const pluginFields = computed(() => {
  const sc = props.snap.pluginModal.schema;
  return sc && Array.isArray(sc.fields) ? sc.fields.filter((f) => f && f.key) : [];
});

function fieldSelectLabels(f) {
  return (f.options || []).map((opt) => (typeof opt === "object" && opt !== null ? String(opt.label || opt.value) : String(opt)));
}

function fieldSelectValues(f) {
  return (f.options || []).map((opt) => (typeof opt === "object" && opt !== null ? String(opt.value) : String(opt)));
}

function fieldSelectIndex(f) {
  const vals = fieldSelectValues(f);
  const idx = vals.indexOf(String(pluginFormState[f.key] ?? ""));
  return idx >= 0 ? idx : 0;
}

function onFieldSelectPick(f, idx) {
  const vals = fieldSelectValues(f);
  if (idx >= 0 && idx < vals.length) pluginFormState[f.key] = vals[idx];
}

function pickPluginFieldFile(key) {
  props.bridge.pickPluginFieldFileCallback(String(pluginFormState[key] || ""), (picked) => {
    if (picked) pluginFormState[key] = picked;
  });
}

function savePluginForm() {
  const out = {};
  for (const f of pluginFields.value) {
    const k = String(f.key);
    out[k] = f.type === "bool" ? (pluginFormState[k] ? "1" : "0") : String(pluginFormState[k] ?? "");
  }
  props.bridge.savePluginSchemaValues(out);
}

/* --- File Browser BottomSheet (rendered after plugin sheet so it stacks above) --- */
const fbOpen = computed({
  get: () => props.snap.theme === "miuix" && props.snap.browser.open,
  set: (v) => {
    if (!v) props.bridge.closeFileBrowser(false);
  }
});

const fbEntries = computed(() => {
  const d = props.snap.browser.data;
  return d && Array.isArray(d.entries) ? d.entries : [];
});

const fbMetaText = computed(() => {
  const b = props.snap.browser;
  if (b.loading) return t("fb.loading");
  if (b.error) return t("fb.loadFailed", { error: b.error });
  if (!b.data) return "";
  const entries = fbEntries.value;
  return b.data.truncated
    ? t("fb.metaTruncated", {
        shown: entries.length,
        total: b.data.total_matched || entries.length,
        skipped: b.data.skipped || 0
      })
    : t("fb.metaSummary", { shown: entries.length, skipped: b.data.skipped || 0 });
});

function onFbEntryClick(ent) {
  if (ent.type === "dir") props.bridge.navigateFileBrowser(ent.path);
  else props.bridge.selectFileFromBrowser(ent.path);
}
</script>

<template>
  <!-- 1. License & Non-Commercial Notice Dialog -->
  <MiuixDialog
    v-model="licenseOpen"
    :title="t('license.title')"
    :close-on-click-modal="!snap.license.mandatory && snap.license.remaining <= 0"
  >
    <div class="pabl-license-wrap">
      <div style="display:flex;justify-content:flex-end;margin-bottom:8px;flex:0 0 auto;">
        <MiuixButton class="pabl-btn-compact" @click="bridge.toggleLicenseModalLang()">
          {{ t("license.langSwitchBtn") }}
        </MiuixButton>
      </div>

      <div class="pabl-license-scroll">
        <div class="pabl-license-alert">{{ t("license.alertLead") }}</div>
        <ul class="pabl-license-list">
          <li>{{ t("license.itemNoPaidDist") }}</li>
          <li>{{ t("license.itemNoPaidFlash") }}</li>
          <li>{{ t("license.itemPermitted") }}</li>
          <li>{{ t("license.itemIntegrityRisk") }}</li>
        </ul>
        <div class="pabl-path-pill">
          <span>{{ t("license.fullTextLabel") }} </span>
          <a
            class="pabl-link"
            href="https://github.com/WASDDestroy/post-abl-fastboot/blob/main/LICENSE"
            target="_blank"
            rel="noopener noreferrer"
          >
            {{ t("license.fullTextLink") }}
          </a>
        </div>
      </div>

      <div class="pabl-license-footer">
        <div class="pabl-license-hint">
          {{
            snap.license.remaining > 0
              ? t("license.waitHint", { sec: snap.license.remaining })
              : t("license.readyHint")
          }}
        </div>
        <MiuixButton
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.license.remaining > 0"
          @click="bridge.closeLicenseNoticeModal()"
        >
          {{
            snap.license.remaining > 0
              ? t("license.closeWaitBtn", { sec: snap.license.remaining })
              : t("license.closeReadyBtn")
          }}
        </MiuixButton>
      </div>
    </div>
  </MiuixDialog>

  <!-- 2. Plugin Config / Custom WebUI BottomSheet -->
  <MiuixBottomSheet
    v-model="pluginOpen"
    :title="pluginTitle"
    :allow-dismiss="true"
    :close-on-click-modal="true"
  >
    <template #end-action>
      <MiuixButton class="pabl-btn-compact" @click="bridge.closePluginModal()">
        {{ t("plugins.modalCloseBtn") }}
      </MiuixButton>
    </template>

    <div class="pabl-sheet-body">
      <MiuixButton
        v-if="snap.pluginModal.hasSchema && snap.pluginModal.hasWebUi"
        class="pabl-btn-compact pabl-btn-full"
        @click="bridge.switchPluginModalMode()"
      >
        {{ snap.pluginModal.mode === "form" ? t("plugins.openWebUiBtn") : t("plugins.backToFormBtn") }}
      </MiuixButton>

      <template v-if="snap.pluginModal.mode === 'form'">
        <MiuixText
          v-if="snap.pluginModal.schema && snap.pluginModal.schema.description"
          type="body2"
          color="var(--m-color-on-surface-variant-summary)"
        >
          {{ snap.pluginModal.schema.description }}
        </MiuixText>

        <div v-if="!pluginFields.length" style="padding:18px 0;text-align:center;">
          <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
            {{ t("plugins.noFields") }}
          </MiuixText>
        </div>

        <div v-else class="pabl-plugin-field-card">
          <template v-for="(f, idx) in pluginFields" :key="f.key">
            <MiuixSwitchPreference
              v-if="f.type === 'bool'"
              :title="f.label || f.key"
              :summary="f.description || ''"
              :model-value="!!pluginFormState[f.key]"
              @update:model-value="(v) => (pluginFormState[f.key] = !!v)"
            />
            <div v-else-if="f.type === 'select' && Array.isArray(f.options)" class="pabl-dropdown-stacked">
              <MiuixDropdownPreference
                :title="f.label || f.key"
                :summary="f.description || ''"
                :model-value="fieldSelectIndex(f)"
                :items="fieldSelectLabels(f)"
                @update:model-value="(idx) => onFieldSelectPick(f, idx)"
              />
            </div>
            <div v-else-if="f.type === 'file_path'" class="pabl-plugin-field-input">
              <MiuixText type="headline2" weight="medium">{{ f.label || f.key }}</MiuixText>
              <MiuixText v-if="f.description" type="footnote1" color="var(--m-color-on-surface-variant-summary)">
                {{ f.description }}
              </MiuixText>
              <div style="display:flex;gap:8px;align-items:stretch;">
                <MiuixInput
                  style="flex:1 1 auto;min-width:0;"
                  :model-value="String(pluginFormState[f.key] ?? '')"
                  @update:model-value="(v) => (pluginFormState[f.key] = v)"
                />
                <MiuixButton class="pabl-btn-compact" @click="pickPluginFieldFile(f.key)">
                  {{ t("ui.browseDeviceBtn") }}
                </MiuixButton>
              </div>
            </div>
            <div v-else class="pabl-plugin-field-input">
              <MiuixText type="headline2" weight="medium">{{ f.label || f.key }}</MiuixText>
              <MiuixText v-if="f.description" type="footnote1" color="var(--m-color-on-surface-variant-summary)">
                {{ f.description }}
              </MiuixText>
              <MiuixInput
                :model-value="String(pluginFormState[f.key] ?? '')"
                @update:model-value="(v) => (pluginFormState[f.key] = v)"
              />
            </div>
            <MiuixDivider v-if="idx < pluginFields.length - 1" />
          </template>
        </div>

        <MiuixButton type="primary" class="pabl-btn-full" @click="savePluginForm">
          {{ t("plugins.modalSaveBtn") }}
        </MiuixButton>
      </template>

      <template v-else>
        <iframe
          ref="pluginIframeRef"
          class="pabl-iframe"
          sandbox="allow-scripts allow-forms allow-modals"
          :srcdoc="snap.pluginModal.customHtml || ''"
        />
      </template>
    </div>
  </MiuixBottomSheet>

  <!-- 3. File Browser BottomSheet (last in DOM so it stacks above Plugin BottomSheet when invoked via pickFile) -->
  <MiuixBottomSheet
    v-model="fbOpen"
    :title="t('fb.title')"
    :allow-dismiss="true"
    :close-on-click-modal="true"
  >
    <template #end-action>
      <MiuixButton class="pabl-btn-compact" @click="bridge.closeFileBrowser(false)">
        {{ t("fb.closeBtn") }}
      </MiuixButton>
    </template>

    <div class="pabl-sheet-body">
      <div class="pabl-btn-row">
        <MiuixButton class="pabl-btn-compact" @click="bridge.navigateFileBrowser('/storage/emulated/0/Download')">
          {{ t("fb.quickDownload") }}
        </MiuixButton>
        <MiuixButton class="pabl-btn-compact" @click="bridge.navigateFileBrowser('/storage/emulated/0')">
          {{ t("fb.quickSdcard") }}
        </MiuixButton>
        <MiuixButton class="pabl-btn-compact" @click="bridge.navigateFileBrowser('/data/local/tmp')">
          {{ t("fb.quickTmp") }}
        </MiuixButton>
        <MiuixButton
          class="pabl-btn-compact"
          :disabled="snap.browser.loading || !snap.browser.parentPath"
          @click="bridge.navigateFileBrowserUp()"
        >
          {{ t("fb.upBtn") }}
        </MiuixButton>
      </div>

      <div style="display:flex;align-items:center;justify-content:space-between;gap:10px;">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("fb.showAll") }}
        </MiuixText>
        <MiuixSwitch
          :model-value="snap.browser.showAll"
          @update:model-value="(v) => bridge.setBrowserShowAll(!!v)"
        />
      </div>

      <div class="pabl-path-pill">{{ snap.browser.curPath || "-" }}</div>

      <div
        v-if="fbMetaText"
        :class="['pabl-picker-status', snap.browser.error ? 'pabl-tone-err' : '']"
      >
        {{ fbMetaText }}
      </div>

      <div class="pabl-fb-list">
        <div v-if="snap.browser.loading" style="display:flex;justify-content:center;padding:28px;">
          <MiuixProgressIndicator type="infinite" :size="24" />
        </div>
        <div v-else-if="!fbEntries.length" style="text-align:center;padding:24px;">
          <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
            {{ t("fb.emptyDir") }}
          </MiuixText>
        </div>
        <template v-else>
          <template v-for="(ent, idx) in fbEntries" :key="ent.path || ent.name">
            <MiuixBasicComponent
              :title="ent.name"
              :title-color="ent.type === 'dir' ? 'var(--m-color-primary)' : undefined"
              clickable
              @click="onFbEntryClick(ent)"
            >
              <template #start>
                <MiuixIcon
                  :icon="ent.type === 'dir' ? Folder : FileIcon"
                  :size="20"
                  :color="ent.type === 'dir' ? 'var(--m-color-primary)' : 'var(--m-color-on-surface-variant-summary)'"
                />
              </template>
              <template #end>
                <span class="pabl-picker-status">
                  {{ ent.type === "dir" ? "" : bridge.fmtSizeShort(ent.size || 0) }}
                </span>
              </template>
            </MiuixBasicComponent>
            <MiuixDivider v-if="idx < fbEntries.length - 1" />
          </template>
        </template>
      </div>
    </div>
  </MiuixBottomSheet>
</template>
