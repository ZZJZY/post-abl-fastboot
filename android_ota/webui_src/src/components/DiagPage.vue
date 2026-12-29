<script setup>
import { computed } from "vue";
import {
  MiuixCard,
  MiuixArrowPreference,
  MiuixDropdownPreference,
  MiuixButton,
  MiuixDivider,
  MiuixProgressIndicator,
  MiuixSmallTitle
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

const themeItems = computed(() => [t("theme.miuix"), t("theme.console")]);
const themeIdx = computed(() => (props.snap.theme === "console" ? 1 : 0));
function onThemePick(idx) {
  const target = idx === 1 ? "console" : "miuix";
  if (target !== props.snap.theme) {
    props.bridge.setUiTheme(target);
  }
}
</script>

<template>
  <div class="pabl-page-enter">
    <MiuixSmallTitle class="pabl-small-title" :text="cleanTitle(t('sec5.title'))" />
    <MiuixCard class="pabl-card-gap">
      <div class="pabl-card-pad" style="display:flex;flex-direction:column;gap:10px;">
        <div>
          <MiuixButton
            type="primary"
            class="pabl-btn-compact"
            :disabled="snap.statusLoading"
            @click="bridge.refreshStatus()"
          >
            <MiuixProgressIndicator
              v-if="snap.statusLoading"
              type="infinite"
              :size="16"
              style="margin-right:6px;"
            />
            {{ snap.statusLoading ? t("sec5.loading") : t("sec5.refreshStatusBtn") }}
          </MiuixButton>
        </div>
        <pre class="pabl-pre">{{ snap.logs.status || t("sec5.statusPlaceholder") }}</pre>
      </div>
    </MiuixCard>

    <MiuixCard class="pabl-card-gap">
      <MiuixArrowPreference
        :title="t('footer.openLicenseBtn')"
        :summary="t('footer.licenseSummary')"
        @click="bridge.openLicenseNoticeModal(false)"
      />
      <MiuixDivider />
      <MiuixDropdownPreference
        :title="t('theme.label').replace(/[:：]\s*$/, '')"
        :model-value="themeIdx"
        :items="themeItems"
        @update:model-value="onThemePick"
      />
    </MiuixCard>
  </div>
</template>
