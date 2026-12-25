[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  # SM8735 onyx GIC: override SM8750 (Pakala) bases in Silicon/QC/Sm8750/QcomPkg/QcomPkg.dsc.inc
  # (0x16000000/0x16080000 -> external abort). Onyx vendor_boot DTB interrupt-controller@17100000:
  # reg = <0x17100000 0x10000>, <0x17180000 0x200000>.
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x17100000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x17180000

  # Redmi Turbo 4 Pro (onyx, O10U) 1280x2772 LTPO CMD-Mode OLED
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1280
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2772

  # SMBIOS Info (Redmi Turbo 4 Pro / dada)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"25053RT47C"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"onyx"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"onyx"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1280
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2772
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1280
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2772
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|160  # 1280 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|145     # 2772 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|160       # 1280 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|145          # 2772 / 19
