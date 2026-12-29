[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  gAndromedaPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"Snapdragon (TM) 8 Gen 3"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosProcessorRetailModel|"SM8650"

  # Redmi K80 (zorn, O11 42 02 0a) 1440x3200 LTPO OLED
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1440
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|3200

  # SMBIOS Info (Redmi K80 / zorn)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"24117RK2CC"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Redmi K80"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi K80"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"zorn"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"zorn"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE
  gQcomTokenSpaceGuid.PcdPablNoAvbSupported|TRUE

  # Top safe-area inset for centered punch-hole camera cutout (1440x3200)
  gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1440
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|3200
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1440
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|3200
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|180  # 1440 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|168     # 3200 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|180       # 1440 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|168          # 3200 / 19
