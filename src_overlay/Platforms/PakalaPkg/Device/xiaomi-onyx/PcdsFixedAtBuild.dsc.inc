[PcdsFixedAtBuild.common]
  gArmTokenSpaceGuid.PcdSystemMemorySize|0x300000000        # 12GB baseline (RamPartitionDxe probes full RAM)

  # SM8735/Tuna onyx GIC: override SM8750 (Pakala) bases in QcomPkg.dsc.inc
  # (0x16000000/0x16080000 -> external abort). Onyx vendor_boot DTB:
  # interrupt-controller@17100000: GICD=0x17100000 (0x10000), GICR=0x17180000 (0x200000);
  # msi-controller@17140000 (ITS, same +0x40000 slot as SM8750).
  gArmTokenSpaceGuid.PcdGicDistributorBase|0x17100000
  gArmTokenSpaceGuid.PcdGicRedistributorsBase|0x17180000
  gArmTokenSpaceGuid.PcdGicInterruptInterfaceBase|0x17140000

  gAndromedaPkgTokenSpaceGuid.PcdSmbiosProcessorModel|"Snapdragon (TM) 8s Gen 4"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosProcessorRetailModel|"SM8735"

  # Redmi Turbo 4 Pro (onyx, O10U 42 02 0a) 1280x2772 LTPO VID-Mode OLED
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferWidth|1280
  gAndromedaPkgTokenSpaceGuid.PcdMipiFrameBufferHeight|2772

  # SMBIOS Info (Redmi Turbo 4 Pro / onyx)
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemBrand|"Xiaomi"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"25053RT47C"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosSystemModel|"Redmi Turbo 4 Pro"
  gAndromedaPkgTokenSpaceGuid.PcdSmbiosBoardModel|"onyx"

  gAndromedaPkgTokenSpaceGuid.PcdABLProduct|"onyx"
  gAndromedaPkgTokenSpaceGuid.PcdBootHwWdogGuard|TRUE
  gQcomTokenSpaceGuid.PcdPablNoAvbSupported|TRUE

  # Top safe-area inset for centered punch-hole camera cutout (1280x2772)
  gQcomTokenSpaceGuid.PcdPablTopSafeAreaPx|120

[PcdsDynamicDefault.common]
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoHorizontalResolution|1280
  gEfiMdeModulePkgTokenSpaceGuid.PcdVideoVerticalResolution|2772
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoHorizontalResolution|1280
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupVideoVerticalResolution|2772
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutColumn|160  # 1280 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdSetupConOutRow|145     # 2772 / 19
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutColumn|160       # 1280 / 8
  gEfiMdeModulePkgTokenSpaceGuid.PcdConOutRow|145          # 2772 / 19
