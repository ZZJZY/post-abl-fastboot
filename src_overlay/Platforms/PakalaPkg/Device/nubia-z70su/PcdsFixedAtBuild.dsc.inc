[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x400000000        # 16GB baseline (RamPartitionDxe probes full RAM)

  # Nubia Z70S Ultra Photographer Edition (NX737J / PQ84A02) 1216x2688 BOE AMOLED CMD-Mode OLED
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1216
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2688

  # SMBIOS Info (Nubia Z70S Ultra / PQ84A02)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Nubia"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"NX737J"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Nubia Z70S Ultra"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Nubia Z70S Ultra"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"PQ84A02"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"z70su"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE
  gQcomTokenSpaceGuid.PcdPablNoAvbSupported|TRUE

  # Top safe-area inset for centered punch-hole camera cutout (1216x2688)
  gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1216
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2688
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1216
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2688
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|152  # 1216 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|141     # 2688 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|152       # 1216 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|141          # 2688 / 19
