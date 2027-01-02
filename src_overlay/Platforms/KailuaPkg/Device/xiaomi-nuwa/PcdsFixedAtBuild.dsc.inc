[PcdsFixedAtBuild.common]
gAndromedaPkgTokenSpaceGuid.PcdPablEarlyVerboseScreenLog|FALSE
gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1440
gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|3200
# SM8550 MDSS INTF_1_TEAR_AUTOREFRESH_CONFIG offset (from HWIODxe "MDSS" base):
# stock Panel_M2_38_0c_0a_dsc_cmd.xml sets DSIAutoRefreshFrameNumDiv=60 (1 FPS);
# lower to 1 (60 FPS) when BIT31 AUTOREFRESH_ENABLE is active.
gAndromedaPkgTokenSpaceGuid.PcdMipiAutoRefreshRegOffset|0x362B4

# Display Caller
gAndromedaPkgTokenSpaceGuid.PcdDisplayCallerExitDisableDisplay|TRUE
gAndromedaPkgTokenSpaceGuid.PcdDisplayCallerStallBeforeEnable|1000

# Smbios Info (Xiaomi 13 Pro / nuwa / M2)
gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Xiaomi 13 Pro"
gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Xiaomi 13 Pro"
gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"2210132C"
gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"nuwa"

gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"nuwa"

gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE

# Top safe-area inset for centered punch-hole camera cutout (1440x3200)
gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1440
gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|3200
gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1440
gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|3200
gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|180  # = 1440 / EFI_GLYPH_WIDTH(8)
gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|168    # = 3200 / EFI_GLYPH_HEIGHT(19)
gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|180       # = 1440 / EFI_GLYPH_WIDTH(8)
gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|168         # = 3200 / EFI_GLYPH_HEIGHT(19)
