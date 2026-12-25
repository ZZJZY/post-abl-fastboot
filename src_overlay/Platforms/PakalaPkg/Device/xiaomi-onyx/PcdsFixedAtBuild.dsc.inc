[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  # Redmi Turbo 4 Pro (O3 / dada) 1236x2750 LTPO CMD-Mode OLED
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1236
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2750

  # SMBIOS Info (Redmi Turbo 4 Pro / dada)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"25053RT47C"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"onyx"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"onyx"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1236
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2750
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1236
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2750
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|154  # 1236 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|144     # 2750 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|154       # 1236 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|144          # 2750 / 19
