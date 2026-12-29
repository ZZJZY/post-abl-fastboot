[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  # Redmi K90 (annibale / P11) 1156x2510 CMD-Mode OLED (Panel_P11_42_0d_0a)
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1156
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2510

  # SMBIOS Info (Redmi K90 / annibale)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"2510DRK44C"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Redmi K90"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi K90"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"annibale"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"annibale"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE

  # Top safe-area inset for centered punch-hole camera cutout (1156x2510)
  gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1156
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2510
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1156
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2510
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|144  # 1156 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|132     # 2510 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|144       # 1156 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|132          # 2510 / 19
