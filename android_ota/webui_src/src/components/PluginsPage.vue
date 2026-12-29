<script setup>
import { computed } from "vue";
import {
  MiuixCard,
  MiuixButton,
  MiuixDivider,
  MiuixInput,
  MiuixProgressIndicator,
  MiuixSmallTitle,
  MiuixSwitch,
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

const plugins = computed(() => {
  const cfg = props.snap.config;
  return cfg && Array.isArray(cfg.plugins) ? cfg.plugins : [];
});

const pluginPickerStatus = computed(() => {
  const p = props.snap.pickers.plugin;
  if (p.mode === "local" && p.localPath) {
    return { text: t("ui.fileLocalPath", { path: p.localPath }), cls: "ok" };
  }
  if (p.mode === "stream" && p.fileName) {
    return { text: t("ui.fileSafStream", { name: p.fileName, size: p.fileSize }), cls: "" };
  }
  return { text: t("ui.fileNone"), cls: "" };
});

function stateTone(p) {
  const st = (p.state && p.state.status) || "IDLE";
  if (st === "ERROR" || st === "INVALID") return "pabl-tone-err";
  if (st === "WARN") return "pabl-tone-warn";
  return "pabl-tone-ok";
}

function stateText(p) {
  const st = p.state || {};
  const name = st.status || "IDLE";
  return t("plugins.stateLabel", { state: name + (st.message ? " - " + st.message : "") });
}

function pluginEffectiveEnabled(p) {
  const m = props.snap.pluginPendingMap;
  if (m && p && p.id && Object.prototype.hasOwnProperty.call(m, p.id)) {
    return !!m[p.id].enabled;
  }
  return !!(p && p.enabled);
}

function pluginTogglePending(p) {
  const m = props.snap.pluginPendingMap;
  return !!(m && p && p.id && m[p.id] && m[p.id].pending);
}

function eventsText(p) {
  const evs = Array.isArray(p.events) ? p.events.join(", ") : "";
  return t("plugins.eventsLabel", { events: evs || "-" });
}
</script>

<template>
  <div class="pabl-page-enter">
    <MiuixSmallTitle class="pabl-small-title" :text="t('plugins.title')" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:10px;">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("plugins.desc") }}
        </MiuixText>
        <div>
          <MiuixButton
            class="pabl-btn-compact"
            :disabled="snap.configLoading || snap.pluginToggleBusy"
            @click="bridge.loadConfig()"
          >
            <MiuixProgressIndicator
              v-if="snap.configLoading"
              type="infinite"
              :size="14"
              style="margin-right:6px;"
            />
            {{ t("plugins.refreshBtn") }}
          </MiuixButton>
        </div>
      </div>

      <MiuixDivider />

      <div v-if="!plugins.length" class="pabl-card-pad">
        <MiuixText type="body2" color="var(--m-color-on-surface-variant-summary)">
          {{ t("plugins.empty") }}
        </MiuixText>
      </div>

      <template v-for="(p, idx) in plugins" :key="p.id">
        <div class="pabl-plugin-item">
          <div class="pabl-plugin-head">
            <div style="min-width:0;flex:1 1 auto;">
              <span class="pabl-plugin-title">{{ p.name || p.id }}</span>
              <span class="pabl-plugin-badge">{{ bridge.pluginSourceLabel(p.source) }}</span>
              <span v-if="pluginTogglePending(p)" class="pabl-plugin-meta pabl-tone-warn" style="margin-left:6px;">
                {{ t("plugins.syncingTag") }}
              </span>
              <div class="pabl-plugin-meta">{{ p.id }}</div>
            </div>
            <MiuixSwitch
              :model-value="pluginEffectiveEnabled(p)"
              @update:model-value="(val) => bridge.togglePluginEnabled(p.id, !!val)"
            />
          </div>

          <div v-if="p.description" class="pabl-plugin-meta">{{ p.description }}</div>
          <div class="pabl-plugin-meta">{{ eventsText(p) }}</div>
          <div :class="['pabl-plugin-meta', stateTone(p)]">{{ stateText(p) }}</div>

          <div v-if="p.has_schema || p.has_web_ui || p.source === 'user' || p.source === 'user_override'" class="pabl-btn-row" style="margin-top:4px;">
            <MiuixButton
              v-if="p.has_schema || p.has_web_ui"
              class="pabl-btn-compact"
              @click="bridge.openPluginConfigModal(p.id)"
            >
              {{ t("plugins.configureBtn") }}
            </MiuixButton>
            <MiuixButton
              v-if="p.source === 'user' || p.source === 'user_override'"
              class="pabl-btn-compact"
              @click="bridge.removeUserPlugin(p.id, p.source === 'user_override')"
            >
              {{ p.source === "user_override" ? t("plugins.restoreBuiltinBtn") : t("plugins.removeBtn") }}
            </MiuixButton>
          </div>
        </div>
        <MiuixDivider v-if="idx < plugins.length - 1" />
      </template>
    </MiuixCard>

    <MiuixSmallTitle class="pabl-small-title" :text="t('plugins.installTitle').replace(/[:：]\s*$/, '')" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad pabl-picker-stack">
        <MiuixInput
          :model-value="snap.pickers.plugin.inputValue"
          :placeholder="t('plugins.installPathPlaceholder')"
          :disabled="snap.pluginInstallBusy"
          @update:model-value="(v) => bridge.setPickerPath('plugin', v)"
        />
        <div class="pabl-btn-row pabl-btn-row--stretch">
          <MiuixButton
            class="pabl-btn-compact"
            :disabled="snap.pluginInstallBusy"
            @click="bridge.openFileBrowser('plugin')"
          >
            {{ t("ui.browseDeviceBtn") }}
          </MiuixButton>
          <MiuixButton
            class="pabl-btn-compact"
            :disabled="snap.pluginInstallBusy"
            @click="bridge.triggerFilePicker('plugin')"
          >
            {{ t("ui.safFileBtn") }}
          </MiuixButton>
        </div>
        <div :class="['pabl-picker-status', pluginPickerStatus.cls === 'ok' ? 'pabl-tone-ok' : '']">
          {{ pluginPickerStatus.text }}
        </div>
        <MiuixButton
          type="primary"
          class="pabl-btn-full"
          :disabled="snap.pluginInstallBusy"
          @click="bridge.installPluginZipUnified()"
        >
          {{ t("plugins.installBtn") }}
        </MiuixButton>
        <pre class="pabl-pre pabl-pre--scroll">{{ snap.logs.pluginInstall || t("plugins.installIdle") }}</pre>
      </div>
    </MiuixCard>
  </div>
</template>
