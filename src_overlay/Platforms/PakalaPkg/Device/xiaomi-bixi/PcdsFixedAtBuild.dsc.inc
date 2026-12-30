[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  # Xiaomi MIX Flip 2 (O8 / bixi) 1224x2912 LTPO CMD-Mode OLED (Primary Inner Display)
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1224
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2912

  # SMBIOS Info (Xiaomi MIX Flip 2 / bixi)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"2505APX7BC"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Xiaomi MIX Flip 2"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Xiaomi MIX Flip 2"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"bixi"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"bixi"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE

  # Top safe-area inset for centered punch-hole camera cutout (1224x2912)
  gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1224
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2912
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1224
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2912
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|153  # 1224 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|153     # 2912 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|153       # 1224 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|153          # 2912 / 19
