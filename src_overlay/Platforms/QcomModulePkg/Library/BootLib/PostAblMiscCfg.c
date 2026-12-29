/*
 * Copyright (c) 2026 PABL-FB Contributors. All rights reserved.
 * SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
 *
 * Persistent misc partition configuration (PABL/PABU/PABR/PABV),
 * one-shot boot actions, and reboot helpers extracted from MenuKeysDetection.c.
 */

#include "AutoGen.h"
#include "FastbootVersionInfo.h"
#ifndef PABL_FB_VERSION_CODE
#define PABL_FB_VERSION_CODE 0U
#endif
#ifndef PABL_FB_VERSION_NAME
#define PABL_FB_VERSION_NAME "v0.0.0-dev"
#endif

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootLinux.h>
#include <Library/Debug.h>
#include <Library/DebugLib.h>
#include <Library/DeviceInfo.h>
#include <Library/DrawUI.h>
#include <Library/FastbootMenu.h>
#include <Library/LinuxLoaderLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/OemPlatformLib.h>
#include <Library/PablI18n.h>
#include <Library/PartitionTableUpdate.h>
#include <Library/PrintLib.h>
#include <Library/Recovery.h>
#include <Library/ShutdownServices.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#if defined(USE_SCREEN_FOR_SERIAL_OUTPUT) && (USE_SCREEN_FOR_SERIAL_OUTPUT == 1)
#include <Library/FrameBufferSerialPortLib.h>
#endif
#include <Uefi.h>

STATIC BOOLEAN mBootToEspRequested = FALSE;
STATIC BOOLEAN mBootToAndroidRequested = FALSE;
STATIC BOOLEAN mBootToRecoveryRequested = FALSE;
STATIC BOOLEAN mPostAblCfgLoaded = FALSE;
STATIC UINT8   mPrimaryBootTargetCached = POST_ABL_PRIMARY_BOOT_FASTBOOT;
STATIC BOOLEAN mScreenLogDisplayCached = TRUE;
STATIC BOOLEAN mRecordEarlyKlogCached = FALSE;
STATIC UINT8   mUiLanguageCached = PABL_UI_LANG_EN;
STATIC UINT8   mBootWdogModeCached = POST_ABL_BOOT_WDOG_DEFAULT;
STATIC BOOLEAN mAvb2PassthroughCached = FALSE;
STATIC BOOLEAN mNoAvbOrangeModeCached = FALSE;
STATIC BOOLEAN mLicenseTermsAcceptedCached = FALSE;
STATIC UINT8   mUiProfileCached = PABL_UI_PROFILE_AUTO;
STATIC UINT8   mColorModeCached = PABL_COLOR_MODE_AUTO;
STATIC BOOLEAN mLicenseTermsDeclined = FALSE;
STATIC BOOLEAN mScreenLogTempSuppressed = FALSE;

#define POST_ABL_MISC_OFFSET         0x1000U
#define POST_ABL_MISC_MAGIC          0x4C424150U /* 'PABL' */
#define POST_ABL_MISC_VERSION        1U
#define POST_ABL_MISC_WRITE_ATTEMPTS 3U

#pragma pack(1)
typedef struct {
  UINT32 Magic;
  UINT16 Version;
  UINT8  PrimaryBootEsp;
  UINT8  OneShotAction;
  UINT8  DisableScreenLog;
  UINT8  RecordEarlyKlog;
  UINT8  UiLanguage;
  UINT8  BootWdogMode;
  UINT8  Avb2Passthrough;
  UINT8  NoAvbOrangeMode;
  UINT8  LicenseTermsAccepted;
  UINT8  UiProfile;
  UINT8  ColorMode;
  UINT8  Reserved[11];
  UINT32 Crc32;
} POST_ABL_MISC_CFG;
#pragma pack()

STATIC_ASSERT (sizeof (POST_ABL_MISC_CFG) == 32, "POST_ABL_MISC_CFG size mismatch");
STATIC_ASSERT (OFFSET_OF (POST_ABL_MISC_CFG, UiProfile) == 15, "POST_ABL_MISC_CFG UiProfile offset mismatch");
STATIC_ASSERT (OFFSET_OF (POST_ABL_MISC_CFG, ColorMode) == 16, "POST_ABL_MISC_CFG ColorMode offset mismatch");
STATIC_ASSERT (OFFSET_OF (POST_ABL_MISC_CFG, Crc32) == 28, "POST_ABL_MISC_CFG Crc32 offset mismatch");
STATIC_ASSERT (sizeof (PABL_UPDATE_HINT) == 128, "PABL_UPDATE_HINT size mismatch");
STATIC_ASSERT (OFFSET_OF (PABL_UPDATE_HINT, Crc32) == 124, "PABL_UPDATE_HINT Crc32 offset mismatch");
STATIC_ASSERT (sizeof (PABL_BOOT_VER_STAMP) == 64, "PABL_BOOT_VER_STAMP size mismatch");
STATIC_ASSERT (OFFSET_OF (PABL_BOOT_VER_STAMP, Crc32) == 60, "PABL_BOOT_VER_STAMP Crc32 offset mismatch");

STATIC EFI_STATUS
WritePostAblMiscCfg (
  IN UINT8   PrimaryBootTarget,
  IN UINT8   OneShotAction,
  IN BOOLEAN ScreenLogDisplay,
  IN BOOLEAN RecordEarlyKlog,
  IN UINT8   UiLanguage,
  IN UINT8   BootWdogMode,
  IN BOOLEAN Avb2Passthrough,
  IN BOOLEAN NoAvbOrangeMode,
  IN BOOLEAN LicenseTermsAccepted,
  IN UINT8   UiProfile,
  IN UINT8   ColorMode
  );

STATIC VOID
ApplyScreenLogDisplaySetting (
  IN BOOLEAN Enabled
  )
{
  BOOLEAN Effective = Enabled && !mScreenLogTempSuppressed;
  if (Effective) {
    BackUpBootLogoBltBuffer ();
  }
#if defined(USE_SCREEN_FOR_SERIAL_OUTPUT) && (USE_SCREEN_FOR_SERIAL_OUTPUT == 1)
  FbConSetScreenLogEnabled (Effective);
#else
  (VOID)Effective;
#endif
}

VOID
SetScreenLogTemporarySuppress (
  IN BOOLEAN Suppress
  )
{
  mScreenLogTempSuppressed = Suppress;
  ApplyScreenLogDisplaySetting (mScreenLogDisplayCached);
}

BOOLEAN
IsScreenLogTemporarilySuppressed (
  VOID
  )
{
  return mScreenLogTempSuppressed;
}

STATIC EFI_STATUS
LocateMiscPartitionBlkIo (
  OUT EFI_BLOCK_IO_PROTOCOL **OutBlkIo
  )
{
  EFI_STATUS        Status;
  PartiSelectFilter HandleFilter;
  HandleInfo        HandleInfoList[1];
  UINT32            MaxHandles;
  UINT32            BlkIOAttrib;
  CHAR16            MiscLabel[] = L"misc";
  EFI_GUID          MiscGuid = gEfiMiscPartitionGuid;

  if (OutBlkIo == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  *OutBlkIo = NULL;

  BlkIOAttrib = BLK_IO_SEL_MEDIA_TYPE_NON_REMOVABLE |
                BLK_IO_SEL_PARTITIONED_GPT |
                BLK_IO_SEL_MATCH_PARTITION_LABEL;
  ZeroMem (&HandleFilter, sizeof (HandleFilter));
  HandleFilter.PartitionLabel = MiscLabel;
  MaxHandles = ARRAY_SIZE (HandleInfoList);

  Status = GetBlkIOHandles (BlkIOAttrib, &HandleFilter, HandleInfoList, &MaxHandles);
  if (EFI_ERROR (Status) || MaxHandles == 0) {
    BlkIOAttrib = BLK_IO_SEL_MEDIA_TYPE_NON_REMOVABLE |
                  BLK_IO_SEL_PARTITIONED_GPT |
                  BLK_IO_SEL_MATCH_PARTITION_TYPE_GUID;
    ZeroMem (&HandleFilter, sizeof (HandleFilter));
    HandleFilter.PartitionType = &MiscGuid;
    MaxHandles = ARRAY_SIZE (HandleInfoList);
    Status = GetBlkIOHandles (BlkIOAttrib, &HandleFilter, HandleInfoList, &MaxHandles);
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (MaxHandles == 0 || HandleInfoList[0].BlkIo == NULL ||
      HandleInfoList[0].BlkIo->Media == NULL ||
      HandleInfoList[0].BlkIo->Media->BlockSize == 0) {
    return EFI_NOT_FOUND;
  }

  *OutBlkIo = HandleInfoList[0].BlkIo;
  return EFI_SUCCESS;
}

STATIC VOID
LogPostAblMiscBcb (
  IN EFI_BLOCK_IO_PROTOCOL *BlkIo
  )
{
  UINT32 BlockSize;
  UINT8  *Buf;
  CHAR8  Cmd[33];
  UINTN  i;

  BlockSize = BlkIo->Media->BlockSize;
  if (BlockSize == 0) {
    return;
  }
  Buf = AllocateZeroPool (BlockSize);
  if (Buf == NULL) {
    return;
  }
  if (!EFI_ERROR (BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, 0, BlockSize, Buf))) {
    for (i = 0; i < 32; i++) {
      Cmd[i] = (Buf[i] >= 0x20 && Buf[i] < 0x7F) ? (CHAR8)Buf[i] : '.';
    }
    Cmd[32] = '\0';
    DEBUG ((EFI_D_WARN, "Post-ABL misc BCB[0..31]='%a'\n", Cmd));
  }
  FreePool (Buf);
}

STATIC EFI_STATUS
ReadMiscCfgAtOffset (
  IN  EFI_BLOCK_IO_PROTOCOL *BlkIo,
  IN  UINTN                 Offset,
  OUT POST_ABL_MISC_CFG     *OutCfg
  )
{
  EFI_STATUS Status;
  UINT32     BlockSize;
  EFI_LBA    Lba;
  UINTN      OffsetInBlock;
  UINT8      *Buf;
  UINT32     CalcCrc = 0;

  BlockSize = BlkIo->Media->BlockSize;
  if (BlockSize == 0) {
    return EFI_BAD_BUFFER_SIZE;
  }
  Lba = (EFI_LBA)(Offset / BlockSize);
  OffsetInBlock = Offset % BlockSize;
  if (OffsetInBlock + sizeof (*OutCfg) > BlockSize ||
      Lba > BlkIo->Media->LastBlock) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Buf = AllocateZeroPool (BlockSize);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }
  Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
  if (!EFI_ERROR (Status)) {
    CopyMem (OutCfg, Buf + OffsetInBlock, sizeof (*OutCfg));
  }
  FreePool (Buf);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "ReadMiscCfgAtOffset: ReadBlocks at 0x%x failed: %r\n", Offset, Status));
    return Status;
  }

  if (OutCfg->Magic != POST_ABL_MISC_MAGIC ||
      OutCfg->Version != POST_ABL_MISC_VERSION) {
    return EFI_NOT_FOUND;
  }

  Status = gBS->CalculateCrc32 (OutCfg, OFFSET_OF (POST_ABL_MISC_CFG, Crc32), &CalcCrc);
  if (EFI_ERROR (Status) || CalcCrc != OutCfg->Crc32) {
    DEBUG ((EFI_D_ERROR,
            "Post-ABL misc cfg CRC mismatch at 0x%x (got 0x%08x, expected 0x%08x)\n",
            Offset,
            CalcCrc,
            OutCfg->Crc32));
    return EFI_CRC_ERROR;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
WriteMiscCfgAtOffset (
  IN EFI_BLOCK_IO_PROTOCOL *BlkIo,
  IN UINTN                 Offset,
  IN POST_ABL_MISC_CFG     *Cfg
  )
{
  EFI_STATUS Status;
  UINT32     BlockSize;
  EFI_LBA    Lba;
  UINTN      OffsetInBlock;
  UINT8      *Buf;
  UINT8      *VerifyBuf;
  UINT32     Attempt;

  BlockSize = BlkIo->Media->BlockSize;
  if (BlockSize == 0) {
    return EFI_BAD_BUFFER_SIZE;
  }
  Lba = (EFI_LBA)(Offset / BlockSize);
  OffsetInBlock = Offset % BlockSize;
  if (OffsetInBlock + sizeof (*Cfg) > BlockSize ||
      Lba > BlkIo->Media->LastBlock) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Buf = AllocateZeroPool (BlockSize);
  VerifyBuf = AllocateZeroPool (BlockSize);
  if (Buf == NULL || VerifyBuf == NULL) {
    if (Buf != NULL) {
      FreePool (Buf);
    }
    if (VerifyBuf != NULL) {
      FreePool (VerifyBuf);
    }
    return EFI_OUT_OF_RESOURCES;
  }

  Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
  if (EFI_ERROR (Status)) {
    ZeroMem (Buf, BlockSize);
  }
  CopyMem (Buf + OffsetInBlock, Cfg, sizeof (*Cfg));

  /* Write, flush and read back; UFS can swallow a write that is not
   * committed, so verify the exact struct byte-for-byte and retry. */
  for (Attempt = 0U; Attempt < POST_ABL_MISC_WRITE_ATTEMPTS; Attempt++) {
    Status = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR,
              "WriteMiscCfgAtOffset: WriteBlocks at 0x%x failed (attempt %u): %r\n",
              Offset, Attempt + 1U, Status));
      continue;
    }

    if (BlkIo->FlushBlocks != NULL) {
      Status = BlkIo->FlushBlocks (BlkIo);
      if (EFI_ERROR (Status)) {
        DEBUG ((EFI_D_ERROR,
                "WriteMiscCfgAtOffset: FlushBlocks at 0x%x failed (attempt %u): %r\n",
                Offset, Attempt + 1U, Status));
        continue;
      }
    }

    Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, VerifyBuf);
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR,
              "WriteMiscCfgAtOffset: verify ReadBlocks at 0x%x failed (attempt %u): %r\n",
              Offset, Attempt + 1U, Status));
      continue;
    }

    if (CompareMem (VerifyBuf + OffsetInBlock, Cfg, sizeof (*Cfg)) == 0) {
      DEBUG ((EFI_D_WARN,
              "WriteMiscCfgAtOffset: stored cfg at misc+0x%x (terms=%u oneshot=%u uiprofile=%u color=%u crc=0x%08x attempt=%u)\n",
              Offset,
              Cfg->LicenseTermsAccepted ? 1U : 0U,
              Cfg->OneShotAction,
              Cfg->UiProfile,
              Cfg->ColorMode,
              Cfg->Crc32,
              Attempt + 1U));
      FreePool (VerifyBuf);
      FreePool (Buf);
      return EFI_SUCCESS;
    }

    DEBUG ((EFI_D_ERROR,
            "WriteMiscCfgAtOffset: read-back mismatch at 0x%x (attempt %u)\n",
            Offset, Attempt + 1U));
  }

  FreePool (VerifyBuf);
  FreePool (Buf);
  return EFI_DEVICE_ERROR;
}

STATIC EFI_STATUS
ReadPostAblMiscCfg (
  OUT UINT8   *OutPrimaryBootTarget,
  OUT UINT8   *OutOneShotAction,
  OUT BOOLEAN *OutScreenLogDisplay,
  OUT BOOLEAN *OutRecordEarlyKlog,
  OUT UINT8   *OutUiLanguage,
  OUT UINT8   *OutBootWdogMode,
  OUT BOOLEAN *OutAvb2Passthrough,
  OUT BOOLEAN *OutNoAvbOrangeMode,
  OUT BOOLEAN *OutLicenseTermsAccepted,
  OUT UINT8   *OutUiProfile,
  OUT UINT8   *OutColorMode
  )
{
  EFI_STATUS            Status;
  EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
  POST_ABL_MISC_CFG     Cfg;

  if (OutPrimaryBootTarget != NULL) {
    *OutPrimaryBootTarget = POST_ABL_PRIMARY_BOOT_FASTBOOT;
  }
  if (OutOneShotAction != NULL) {
    *OutOneShotAction = POST_ABL_ONESHOT_NONE;
  }
  if (OutScreenLogDisplay != NULL) {
    *OutScreenLogDisplay = TRUE;
  }
  if (OutRecordEarlyKlog != NULL) {
    *OutRecordEarlyKlog = FALSE;
  }
  if (OutUiLanguage != NULL) {
    *OutUiLanguage = PABL_UI_LANG_EN;
  }
  if (OutBootWdogMode != NULL) {
    *OutBootWdogMode = POST_ABL_BOOT_WDOG_DEFAULT;
  }
  if (OutAvb2Passthrough != NULL) {
    *OutAvb2Passthrough = !FixedPcdGetBool (PcdPablNoAvbSupported);
  }
  if (OutNoAvbOrangeMode != NULL) {
    *OutNoAvbOrangeMode = FALSE;
  }
  if (OutLicenseTermsAccepted != NULL) {
    *OutLicenseTermsAccepted = FALSE;
  }
  if (OutUiProfile != NULL) {
    *OutUiProfile = PABL_UI_PROFILE_AUTO;
  }
  if (OutColorMode != NULL) {
    *OutColorMode = PABL_COLOR_MODE_AUTO;
  }

  Status = LocateMiscPartitionBlkIo (&BlkIo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  LogPostAblMiscBcb (BlkIo);

  Status = ReadMiscCfgAtOffset (BlkIo, POST_ABL_MISC_OFFSET, &Cfg);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "Post-ABL misc cfg at 0x%x unavailable (%r)\n",
            POST_ABL_MISC_OFFSET,
            Status));
    return Status;
  }

  if (OutPrimaryBootTarget != NULL) {
    *OutPrimaryBootTarget = (Cfg.PrimaryBootEsp <= POST_ABL_PRIMARY_BOOT_ANDROID)
                                ? Cfg.PrimaryBootEsp
                                : POST_ABL_PRIMARY_BOOT_FASTBOOT;
  }
  if (OutOneShotAction != NULL) {
    *OutOneShotAction = Cfg.OneShotAction;
  }
  if (OutScreenLogDisplay != NULL) {
    *OutScreenLogDisplay = (Cfg.DisableScreenLog == 0U);
  }
  if (OutRecordEarlyKlog != NULL) {
    *OutRecordEarlyKlog = (Cfg.RecordEarlyKlog != 0U);
  }
  if (OutUiLanguage != NULL) {
    *OutUiLanguage = (Cfg.UiLanguage < PABL_UI_LANG_MAX)
                         ? Cfg.UiLanguage
                         : PABL_UI_LANG_EN;
  }
  if (OutBootWdogMode != NULL) {
    *OutBootWdogMode = (Cfg.BootWdogMode <= POST_ABL_BOOT_WDOG_ON)
                           ? Cfg.BootWdogMode
                           : POST_ABL_BOOT_WDOG_DEFAULT;
  }
  if (OutAvb2Passthrough != NULL) {
    *OutAvb2Passthrough = !FixedPcdGetBool (PcdPablNoAvbSupported)
                              ? TRUE
                              : (Cfg.Avb2Passthrough != 0U);
  }
  if (OutNoAvbOrangeMode != NULL) {
    *OutNoAvbOrangeMode = !FixedPcdGetBool (PcdPablNoAvbSupported)
                              ? FALSE
                              : (Cfg.NoAvbOrangeMode != 0U);
  }
  if (OutLicenseTermsAccepted != NULL) {
    *OutLicenseTermsAccepted = (Cfg.LicenseTermsAccepted != 0U);
  }
  if (OutUiProfile != NULL) {
    *OutUiProfile = (Cfg.UiProfile < PABL_UI_PROFILE_MAX)
                        ? Cfg.UiProfile
                        : PABL_UI_PROFILE_AUTO;
  }
  if (OutColorMode != NULL) {
    *OutColorMode = (Cfg.ColorMode < PABL_COLOR_MODE_MAX)
                        ? Cfg.ColorMode
                        : PABL_COLOR_MODE_AUTO;
  }
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
WritePostAblMiscCfg (
  IN UINT8   PrimaryBootTarget,
  IN UINT8   OneShotAction,
  IN BOOLEAN ScreenLogDisplay,
  IN BOOLEAN RecordEarlyKlog,
  IN UINT8   UiLanguage,
  IN UINT8   BootWdogMode,
  IN BOOLEAN Avb2Passthrough,
  IN BOOLEAN NoAvbOrangeMode,
  IN BOOLEAN LicenseTermsAccepted,
  IN UINT8   UiProfile,
  IN UINT8   ColorMode
  )
{
  EFI_STATUS            Status;
  EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
  POST_ABL_MISC_CFG     Cfg;
  UINT8                 ClampedTarget;
  UINT8                 ClampedLang;
  UINT8                 ClampedWdogMode;
  UINT8                 ClampedProfile;
  UINT8                 ClampedColorMode;

  ClampedTarget = (PrimaryBootTarget <= POST_ABL_PRIMARY_BOOT_ANDROID)
                      ? PrimaryBootTarget
                      : POST_ABL_PRIMARY_BOOT_FASTBOOT;
  ClampedLang = (UiLanguage < PABL_UI_LANG_MAX)
                    ? UiLanguage
                    : PABL_UI_LANG_EN;
  ClampedWdogMode = (BootWdogMode <= POST_ABL_BOOT_WDOG_ON)
                        ? BootWdogMode
                        : POST_ABL_BOOT_WDOG_DEFAULT;
  ClampedProfile = (UiProfile < PABL_UI_PROFILE_MAX)
                       ? UiProfile
                       : PABL_UI_PROFILE_AUTO;
  ClampedColorMode = (ColorMode < PABL_COLOR_MODE_MAX)
                         ? ColorMode
                         : PABL_COLOR_MODE_AUTO;

  Status = LocateMiscPartitionBlkIo (&BlkIo);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "WritePostAblMiscCfg: locate misc failed: %r\n", Status));
    return Status;
  }

  ZeroMem (&Cfg, sizeof (Cfg));
  Cfg.Magic = POST_ABL_MISC_MAGIC;
  Cfg.Version = POST_ABL_MISC_VERSION;
  Cfg.PrimaryBootEsp = ClampedTarget;
  Cfg.OneShotAction = OneShotAction;
  Cfg.DisableScreenLog = ScreenLogDisplay ? 0U : 1U;
  Cfg.RecordEarlyKlog = RecordEarlyKlog ? 1U : 0U;
  Cfg.UiLanguage = ClampedLang;
  Cfg.BootWdogMode = ClampedWdogMode;
  Cfg.Avb2Passthrough = Avb2Passthrough ? 1U : 0U;
  Cfg.NoAvbOrangeMode = NoAvbOrangeMode ? 1U : 0U;
  Cfg.LicenseTermsAccepted = LicenseTermsAccepted ? 1U : 0U;
  Cfg.UiProfile = ClampedProfile;
  Cfg.ColorMode = ClampedColorMode;
  Status = gBS->CalculateCrc32 (&Cfg, OFFSET_OF (POST_ABL_MISC_CFG, Crc32), &Cfg.Crc32);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = WriteMiscCfgAtOffset (BlkIo, POST_ABL_MISC_OFFSET, &Cfg);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "WritePostAblMiscCfg: write misc+0x%x failed: %r\n",
            POST_ABL_MISC_OFFSET,
            Status));
    return Status;
  }

  mPrimaryBootTargetCached = ClampedTarget;
  mScreenLogDisplayCached = ScreenLogDisplay;
  mRecordEarlyKlogCached = RecordEarlyKlog;
  mUiLanguageCached = ClampedLang;
  mBootWdogModeCached = ClampedWdogMode;
  mAvb2PassthroughCached = Avb2Passthrough;
  mNoAvbOrangeModeCached = NoAvbOrangeMode;
  mLicenseTermsAcceptedCached = LicenseTermsAccepted;
  mUiProfileCached = ClampedProfile;
  mColorModeCached = ClampedColorMode;
  PablI18nSetLanguage (ClampedLang);
  mPostAblCfgLoaded = TRUE;
  return EFI_SUCCESS;
}

BOOLEAN IsBootToEspRequested (VOID)
{
  return mBootToEspRequested;
}

VOID RequestBootToEsp (VOID)
{
  mBootToEspRequested = TRUE;
}

VOID ClearBootToEspRequest (VOID)
{
  mBootToEspRequested = FALSE;
}

BOOLEAN IsBootToAndroidRequested (VOID)
{
  return mBootToAndroidRequested;
}

VOID RequestBootToAndroid (VOID)
{
  mBootToAndroidRequested = TRUE;
}

VOID ClearBootToAndroidRequest (VOID)
{
  mBootToAndroidRequested = FALSE;
}

BOOLEAN IsBootToRecoveryRequested (VOID)
{
  return mBootToRecoveryRequested;
}

VOID RequestBootToRecovery (VOID)
{
  mBootToRecoveryRequested = TRUE;
}

VOID ClearBootToRecoveryRequest (VOID)
{
  mBootToRecoveryRequested = FALSE;
}

VOID
ConsumePostAblOneShotAndInitCfg (
  OUT UINT8 *OutOneShotAction
  )
{
  EFI_STATUS Status;
  UINT8      PrimaryBootTarget = POST_ABL_PRIMARY_BOOT_FASTBOOT;
  UINT8      OneShotAction = POST_ABL_ONESHOT_NONE;
  BOOLEAN    ScreenLogDisplay = TRUE;
  BOOLEAN    RecordEarlyKlog = FALSE;
  UINT8      UiLanguage = PABL_UI_LANG_EN;
  UINT8      BootWdogMode = POST_ABL_BOOT_WDOG_DEFAULT;
  BOOLEAN    Avb2Passthrough = !FixedPcdGetBool (PcdPablNoAvbSupported);
  BOOLEAN    NoAvbOrangeMode = FALSE;
  BOOLEAN    LicenseTermsAccepted = FALSE;
  UINT8      UiProfile = PABL_UI_PROFILE_AUTO;
  UINT8      ColorMode = PABL_COLOR_MODE_AUTO;

  Status = ReadPostAblMiscCfg (&PrimaryBootTarget,
                               &OneShotAction,
                               &ScreenLogDisplay,
                               &RecordEarlyKlog,
                               &UiLanguage,
                               &BootWdogMode,
                               &Avb2Passthrough,
                               &NoAvbOrangeMode,
                               &LicenseTermsAccepted,
                               &UiProfile,
                               &ColorMode);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_WARN,
            "Post-ABL misc cfg unavailable (%r); using defaults\n",
            Status));
    mPrimaryBootTargetCached = POST_ABL_PRIMARY_BOOT_FASTBOOT;
    mScreenLogDisplayCached = TRUE;
    mRecordEarlyKlogCached = FALSE;
    mUiLanguageCached = PABL_UI_LANG_EN;
    mBootWdogModeCached = POST_ABL_BOOT_WDOG_DEFAULT;
    mAvb2PassthroughCached = !FixedPcdGetBool (PcdPablNoAvbSupported);
    mNoAvbOrangeModeCached = FALSE;
    mLicenseTermsAcceptedCached = FALSE;
    mUiProfileCached = PABL_UI_PROFILE_AUTO;
    mColorModeCached = PABL_COLOR_MODE_AUTO;
    PablI18nSetLanguage (PABL_UI_LANG_EN);
    mPostAblCfgLoaded = TRUE;
    ApplyScreenLogDisplaySetting (TRUE);
    if (OutOneShotAction != NULL) {
      *OutOneShotAction = POST_ABL_ONESHOT_NONE;
    }
    return;
  }

  mPrimaryBootTargetCached = PrimaryBootTarget;
  mScreenLogDisplayCached = ScreenLogDisplay;
  mRecordEarlyKlogCached = RecordEarlyKlog;
  mUiLanguageCached = UiLanguage;
  mBootWdogModeCached = BootWdogMode;
  mAvb2PassthroughCached = Avb2Passthrough;
  mNoAvbOrangeModeCached = NoAvbOrangeMode;
  mLicenseTermsAcceptedCached = LicenseTermsAccepted;
  mUiProfileCached = UiProfile;
  mColorModeCached = ColorMode;
  PablI18nSetLanguage (UiLanguage);
  mPostAblCfgLoaded = TRUE;
  DEBUG ((EFI_D_WARN,
          "Post-ABL misc cfg loaded: primary=%u oneshot=%u terms=%u lang=%u uiprofile=%u color=%u\n",
          PrimaryBootTarget,
          OneShotAction,
          LicenseTermsAccepted ? 1U : 0U,
          UiLanguage,
          UiProfile,
          ColorMode));
  ApplyScreenLogDisplaySetting (ScreenLogDisplay);

  if (OneShotAction != POST_ABL_ONESHOT_NONE) {
    Status = WritePostAblMiscCfg (PrimaryBootTarget,
                                  POST_ABL_ONESHOT_NONE,
                                  ScreenLogDisplay,
                                  RecordEarlyKlog,
                                  UiLanguage,
                                  BootWdogMode,
                                  Avb2Passthrough,
                                  NoAvbOrangeMode,
                                  LicenseTermsAccepted,
                                  UiProfile,
                                  ColorMode);
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR,
              "Failed to clear Post-ABL one-shot flag (%u): %r\n",
              OneShotAction,
              Status));
    }
  }

  if (OutOneShotAction != NULL) {
    *OutOneShotAction = OneShotAction;
  }
}

STATIC VOID
EnsurePostAblMiscCfgLoaded (VOID)
{
  if (!mPostAblCfgLoaded) {
    UINT8   PrimaryBootTarget = POST_ABL_PRIMARY_BOOT_FASTBOOT;
    BOOLEAN ScreenLogDisplay = TRUE;
    BOOLEAN RecordEarlyKlog = FALSE;
    UINT8   UiLanguage = PABL_UI_LANG_EN;
    UINT8   BootWdogMode = POST_ABL_BOOT_WDOG_DEFAULT;
    BOOLEAN Avb2Passthrough = !FixedPcdGetBool (PcdPablNoAvbSupported);
    BOOLEAN NoAvbOrangeMode = FALSE;
    BOOLEAN LicenseTermsAccepted = FALSE;
    UINT8   UiProfile = PABL_UI_PROFILE_AUTO;
    UINT8   ColorMode = PABL_COLOR_MODE_AUTO;

    if (!EFI_ERROR (ReadPostAblMiscCfg (&PrimaryBootTarget,
                                         NULL,
                                         &ScreenLogDisplay,
                                         &RecordEarlyKlog,
                                         &UiLanguage,
                                         &BootWdogMode,
                                         &Avb2Passthrough,
                                         &NoAvbOrangeMode,
                                         &LicenseTermsAccepted,
                                         &UiProfile,
                                         &ColorMode))) {
      mPrimaryBootTargetCached = PrimaryBootTarget;
      mScreenLogDisplayCached = ScreenLogDisplay;
      mRecordEarlyKlogCached = RecordEarlyKlog;
      mUiLanguageCached = UiLanguage;
      mBootWdogModeCached = BootWdogMode;
      mAvb2PassthroughCached = Avb2Passthrough;
      mNoAvbOrangeModeCached = NoAvbOrangeMode;
      mLicenseTermsAcceptedCached = LicenseTermsAccepted;
      mUiProfileCached = UiProfile;
      mColorModeCached = ColorMode;
    } else {
      mPrimaryBootTargetCached = POST_ABL_PRIMARY_BOOT_FASTBOOT;
      mScreenLogDisplayCached = TRUE;
      mRecordEarlyKlogCached = FALSE;
      mUiLanguageCached = PABL_UI_LANG_EN;
      mBootWdogModeCached = POST_ABL_BOOT_WDOG_DEFAULT;
      mAvb2PassthroughCached = !FixedPcdGetBool (PcdPablNoAvbSupported);
      mNoAvbOrangeModeCached = FALSE;
      mLicenseTermsAcceptedCached = FALSE;
      mUiProfileCached = PABL_UI_PROFILE_AUTO;
      mColorModeCached = PABL_COLOR_MODE_AUTO;
    }
    PablI18nSetLanguage (mUiLanguageCached);
    mPostAblCfgLoaded = TRUE;
  }
}

VOID
ReloadPostAblMiscCfg (VOID)
{
  mPostAblCfgLoaded = FALSE;
  EnsurePostAblMiscCfgLoaded ();
  ApplyScreenLogDisplaySetting (mScreenLogDisplayCached);
}

UINT8 GetPrimaryBootTarget (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mPrimaryBootTargetCached;
}

CONST CHAR8 *GetPrimaryBootTargetName (IN UINT8 Target)
{
  switch (Target) {
  case POST_ABL_PRIMARY_BOOT_ESP:
    return "UEFI ESP";
  case POST_ABL_PRIMARY_BOOT_ANDROID:
    return "Android (Trailing Boot)";
  case POST_ABL_PRIMARY_BOOT_FASTBOOT:
  default:
    return "Post-ABL Fastboot";
  }
}

CONST CHAR8 *GetPrimaryBootTargetDisplayName (IN UINT8 Target)
{
  switch (Target) {
  case POST_ABL_PRIMARY_BOOT_ESP:
    return PablStr (STR_TARGET_ESP);
  case POST_ABL_PRIMARY_BOOT_ANDROID:
    return PablStr (STR_TARGET_ANDROID);
  case POST_ABL_PRIMARY_BOOT_FASTBOOT:
  default:
    return PablStr (STR_TARGET_PABL);
  }
}

BOOLEAN IsPrimaryBootEspEnabled (VOID)
{
  return (GetPrimaryBootTarget () == POST_ABL_PRIMARY_BOOT_ESP);
}

BOOLEAN IsScreenLogDisplayEnabled (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mScreenLogDisplayCached;
}

BOOLEAN IsRecordEarlyKlogEnabled (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mRecordEarlyKlogCached;
}

UINT8 GetUiLanguage (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mUiLanguageCached;
}

UINT8 GetUiProfileConfig (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mUiProfileCached;
}

UINT8 GetColorModeConfig (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mColorModeCached;
}

CONST CHAR8 *GetColorModeName (IN UINT8 ColorMode)
{
  switch (ColorMode) {
  case PABL_COLOR_MODE_DARK:
    return "dark";
  case PABL_COLOR_MODE_LIGHT:
    return "light";
  case PABL_COLOR_MODE_AUTO:
  default:
    return "auto";
  }
}

CONST CHAR8 *GetUiProfileName (IN UINT8 Profile)
{
  switch (Profile) {
  case PABL_UI_PROFILE_MINIMAL:
    return "minimal";
  case PABL_UI_PROFILE_CONSOLE:
    return "console";
  case PABL_UI_PROFILE_FANCY:
    return "fancy";
  case PABL_UI_PROFILE_AUTO:
  default:
    return "auto";
  }
}

CONST CHAR8 *GetUiProfileDisplayName (IN UINT8 Profile)
{
  switch (Profile) {
  case PABL_UI_PROFILE_MINIMAL:
    return PablStr (STR_UI_PROFILE_MINIMAL);
  case PABL_UI_PROFILE_CONSOLE:
    return PablStr (STR_UI_PROFILE_CONSOLE);
  case PABL_UI_PROFILE_FANCY:
    return PablStr (STR_UI_PROFILE_FANCY);
  case PABL_UI_PROFILE_AUTO:
  default:
    return PablStr (STR_UI_PROFILE_AUTO);
  }
}

UINT8 GetBootHwWdogMode (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mBootWdogModeCached;
}

BOOLEAN IsBootHwWdogEnabled (VOID)
{
  UINT8 Mode = GetBootHwWdogMode ();
  if (Mode == POST_ABL_BOOT_WDOG_OFF) {
    return FALSE;
  }
  if (Mode == POST_ABL_BOOT_WDOG_ON) {
    return TRUE;
  }
  return FixedPcdGetBool (PcdBootHwWdogGuard);
}

BOOLEAN IsAvb2PassthroughEnabled (VOID)
{
  if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
    return TRUE;
  }
  EnsurePostAblMiscCfgLoaded ();
  return mAvb2PassthroughCached;
}

BOOLEAN IsNoAvbOrangeModeEnabled (VOID)
{
  if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
    return FALSE;
  }
  EnsurePostAblMiscCfgLoaded ();
  return mNoAvbOrangeModeCached;
}

BOOLEAN IsLicenseTermsAccepted (VOID)
{
  EnsurePostAblMiscCfgLoaded ();
  return mLicenseTermsAcceptedCached;
}

BOOLEAN IsLicenseTermsDeclined (VOID)
{
  return mLicenseTermsDeclined;
}

VOID SetLicenseTermsDeclined (IN BOOLEAN Declined)
{
  mLicenseTermsDeclined = Declined;
}

EFI_STATUS
SetPrimaryBootTarget (
  IN UINT8 Target
  )
{
  EFI_STATUS Status;

  if (Target > POST_ABL_PRIMARY_BOOT_ANDROID) {
    return EFI_INVALID_PARAMETER;
  }

  Status = WritePostAblMiscCfg (Target, POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetPrimaryBootTarget: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetScreenLogDisplayEnabled (
  IN BOOLEAN Enabled
  )
{
  EFI_STATUS Status;

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                Enabled,
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetScreenLogDisplayEnabled: persist to misc failed: %r\n",
            Status));
    return Status;
  }

  ApplyScreenLogDisplaySetting (Enabled);
  return EFI_SUCCESS;
}

EFI_STATUS
SetRecordEarlyKlogEnabled (
  IN BOOLEAN Enabled
  )
{
  EFI_STATUS Status;

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                Enabled,
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetRecordEarlyKlogEnabled: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetUiLanguage (
  IN UINT8 Lang
  )
{
  EFI_STATUS Status;

  if (Lang >= PABL_UI_LANG_MAX) {
    return EFI_INVALID_PARAMETER;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                Lang,
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetUiLanguage: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetUiProfileConfig (
  IN UINT8 Profile
  )
{
  EFI_STATUS Status;

  if (Profile >= PABL_UI_PROFILE_MAX) {
    return EFI_INVALID_PARAMETER;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                Profile,
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetUiProfileConfig: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetColorModeConfig (
  IN UINT8 ColorMode
  )
{
  EFI_STATUS Status;

  if (ColorMode >= PABL_COLOR_MODE_MAX) {
    return EFI_INVALID_PARAMETER;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                ColorMode);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetColorModeConfig: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetBootHwWdogMode (
  IN UINT8 Mode
  )
{
  EFI_STATUS Status;

  if (Mode > POST_ABL_BOOT_WDOG_ON) {
    return EFI_INVALID_PARAMETER;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                Mode,
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetBootHwWdogMode: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetAvb2PassthroughEnabled (
  IN BOOLEAN Enabled
  )
{
  EFI_STATUS Status;

  if (!FixedPcdGetBool (PcdPablNoAvbSupported) && !Enabled) {
    return EFI_UNSUPPORTED;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                Enabled,
                                IsNoAvbOrangeModeEnabled (),
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetAvb2PassthroughEnabled: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetNoAvbOrangeModeEnabled (
  IN BOOLEAN Enabled
  )
{
  EFI_STATUS Status;

  if (!FixedPcdGetBool (PcdPablNoAvbSupported) && Enabled) {
    return EFI_UNSUPPORTED;
  }

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                Enabled,
                                IsLicenseTermsAccepted (),
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetNoAvbOrangeModeEnabled: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

EFI_STATUS
SetLicenseTermsAccepted (
  IN BOOLEAN Accepted
  )
{
  EFI_STATUS Status;

  Status = WritePostAblMiscCfg (GetPrimaryBootTarget (), POST_ABL_ONESHOT_NONE,
                                IsScreenLogDisplayEnabled (),
                                IsRecordEarlyKlogEnabled (),
                                GetUiLanguage (),
                                GetBootHwWdogMode (),
                                IsAvb2PassthroughEnabled (),
                                IsNoAvbOrangeModeEnabled (),
                                Accepted,
                                GetUiProfileConfig (),
                                GetColorModeConfig ());
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "SetLicenseTermsAccepted: persist to misc failed: %r\n",
            Status));
    return Status;
  }
  return EFI_SUCCESS;
}

STATIC VOID
SanitizeAsciiString (
  IN OUT CHAR8 *Str,
  IN UINTN      Size
  )
{
  UINTN i;

  if (Str == NULL || Size == 0) {
    return;
  }
  for (i = 0; i < Size - 1U; i++) {
    UINT8 Ch = (UINT8)Str[i];
    if (Ch == 0U) {
      break;
    }
    if (Ch < 0x20U || Ch > 0x7EU) {
      Str[i] = '\0';
      break;
    }
  }
  Str[Size - 1U] = '\0';
}

EFI_STATUS
ReadPostAblUpdateHint (
  OUT PABL_UPDATE_HINT *OutHint
  )
{
  EFI_STATUS            Status;
  EFI_BLOCK_IO_PROTOCOL *BlkIo = NULL;
  UINT32                BlockSize;
  EFI_LBA               Lba;
  UINTN                 OffsetInBlock;
  UINT8                 *Buf = NULL;
  PABL_UPDATE_HINT      Hint;
  UINT32                CalcCrc = 0;

  if (OutHint == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  ZeroMem (OutHint, sizeof (*OutHint));

  Status = LocateMiscPartitionBlkIo (&BlkIo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  BlockSize = BlkIo->Media->BlockSize;
  Lba = PABL_UPD_MISC_OFFSET / BlockSize;
  OffsetInBlock = PABL_UPD_MISC_OFFSET % BlockSize;
  if (OffsetInBlock + sizeof (PABL_UPDATE_HINT) > BlockSize ||
      Lba > BlkIo->Media->LastBlock) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Buf = AllocateZeroPool (BlockSize);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
  if (EFI_ERROR (Status)) {
    FreePool (Buf);
    return Status;
  }

  CopyMem (&Hint, Buf + OffsetInBlock, sizeof (Hint));
  FreePool (Buf);

  if (Hint.Magic != PABL_UPD_MISC_MAGIC ||
      Hint.StructVersion != PABL_UPD_MISC_VERSION) {
    return EFI_NOT_FOUND;
  }

  Status = gBS->CalculateCrc32 (&Hint, OFFSET_OF (PABL_UPDATE_HINT, Crc32), &CalcCrc);
  if (EFI_ERROR (Status) || CalcCrc != Hint.Crc32) {
    DEBUG ((EFI_D_ERROR,
            "Post-ABL update hint CRC mismatch (got 0x%08x, expected 0x%08x)\n",
            CalcCrc,
            Hint.Crc32));
    return EFI_CRC_ERROR;
  }

  SanitizeAsciiString (Hint.LatestPablVerName, sizeof (Hint.LatestPablVerName));
  SanitizeAsciiString (Hint.LatestModVerName, sizeof (Hint.LatestModVerName));
  CopyMem (OutHint, &Hint, sizeof (Hint));
  return EFI_SUCCESS;
}

EFI_STATUS
ReadPostAblRtcAnchor (
  OUT PABL_RTC_ANCHOR *OutAnchor
  )
{
  EFI_STATUS             Status;
  EFI_BLOCK_IO_PROTOCOL  *BlkIo = NULL;
  UINT32                 BlockSize;
  EFI_LBA                Lba;
  UINTN                  OffsetInBlock;
  UINT8                  *Buf = NULL;
  PABL_RTC_ANCHOR        Anchor;
  UINT32                 CalcCrc = 0;

  if (OutAnchor == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  ZeroMem (OutAnchor, sizeof (*OutAnchor));

  Status = LocateMiscPartitionBlkIo (&BlkIo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  BlockSize = BlkIo->Media->BlockSize;
  Lba = PABL_RTC_MISC_OFFSET / BlockSize;
  OffsetInBlock = PABL_RTC_MISC_OFFSET % BlockSize;
  if (OffsetInBlock + sizeof (PABL_RTC_ANCHOR) > BlockSize ||
      Lba > BlkIo->Media->LastBlock) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Buf = AllocateZeroPool (BlockSize);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
  if (EFI_ERROR (Status)) {
    FreePool (Buf);
    return Status;
  }

  CopyMem (&Anchor, Buf + OffsetInBlock, sizeof (Anchor));
  FreePool (Buf);

  if (Anchor.Magic != PABL_RTC_MISC_MAGIC) {
    return EFI_NOT_FOUND;
  }
  if (Anchor.StructVersion != PABL_RTC_MISC_VERSION) {
    return EFI_UNSUPPORTED;
  }

  Status = gBS->CalculateCrc32 (&Anchor, OFFSET_OF (PABL_RTC_ANCHOR, Crc32), &CalcCrc);
  if (EFI_ERROR (Status) || CalcCrc != Anchor.Crc32) {
    DEBUG ((EFI_D_ERROR,
            "Post-ABL RTC anchor CRC mismatch (got 0x%08x, expected 0x%08x)\n",
            CalcCrc,
            Anchor.Crc32));
    return EFI_CRC_ERROR;
  }

  if ((Anchor.Flags & PABL_RTC_FLAG_VALID) == 0U ||
      Anchor.AnchorRtcRaw == 0U ||
      Anchor.AnchorUtcSec < PABL_RTC_MIN_UTC_SEC ||
      Anchor.TzOffsetSec < PABL_RTC_MIN_TZ_OFFSET_SEC ||
      Anchor.TzOffsetSec > PABL_RTC_MAX_TZ_OFFSET_SEC) {
    return EFI_COMPROMISED_DATA;
  }

  CopyMem (OutAnchor, &Anchor, sizeof (Anchor));
  return EFI_SUCCESS;
}

EFI_STATUS
RecordPostAblBootVersionStamp (
  IN BOOLEAN BootIntoRecovery,
  IN BOOLEAN MultiSlotBoot
  )
{
  EFI_STATUS             Status;
  EFI_BLOCK_IO_PROTOCOL  *BlkIo = NULL;
  UINT32                 BlockSize;
  EFI_LBA                Lba;
  UINTN                  OffsetInBlock;
  UINT8                  *Buf = NULL;
  UINT8                  *VerifyBuf = NULL;
  PABL_BOOT_VER_STAMP    Stamp;
  UINT32                 Attempt;
  UINT8                  BootSlot = PABL_VER_SLOT_NONE;

  if (MultiSlotBoot) {
    Slot CurSlot = GetCurrentSlotSuffix ();
    if (StrCmp (CurSlot.Suffix, L"_a") == 0) {
      BootSlot = 0U;
    } else if (StrCmp (CurSlot.Suffix, L"_b") == 0) {
      BootSlot = 1U;
    }
  }

  ZeroMem (&Stamp, sizeof (Stamp));
  Stamp.Magic = PABL_VER_MISC_MAGIC;
  Stamp.StructVersion = PABL_VER_MISC_VERSION;
  Stamp.Flags = PABL_VER_FLAG_VALID |
                (BootIntoRecovery ? PABL_VER_FLAG_RECOVERY : 0U);
  Stamp.VerCode = PABL_FB_VERSION_CODE;
  Stamp.BootSlot = BootSlot;
  AsciiStrnCpyS (Stamp.VerName,
                 sizeof (Stamp.VerName),
                 PABL_FB_VERSION_NAME,
                 sizeof (Stamp.VerName) - 1U);
  SanitizeAsciiString (Stamp.VerName, sizeof (Stamp.VerName));

  Status = gBS->CalculateCrc32 (&Stamp,
                                OFFSET_OF (PABL_BOOT_VER_STAMP, Crc32),
                                &Stamp.Crc32);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = LocateMiscPartitionBlkIo (&BlkIo);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  BlockSize = BlkIo->Media->BlockSize;
  if (BlockSize == 0U) {
    return EFI_BAD_BUFFER_SIZE;
  }
  Lba = PABL_VER_MISC_OFFSET / BlockSize;
  OffsetInBlock = PABL_VER_MISC_OFFSET % BlockSize;
  if (OffsetInBlock + sizeof (Stamp) > BlockSize ||
      Lba > BlkIo->Media->LastBlock) {
    return EFI_BAD_BUFFER_SIZE;
  }

  Buf = AllocateZeroPool (BlockSize);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
  if (!EFI_ERROR (Status) &&
      CompareMem (Buf + OffsetInBlock, &Stamp, sizeof (Stamp)) == 0) {
    FreePool (Buf);
    return EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    ZeroMem (Buf, BlockSize);
  }

  VerifyBuf = AllocateZeroPool (BlockSize);
  if (VerifyBuf == NULL) {
    FreePool (Buf);
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (Buf + OffsetInBlock, &Stamp, sizeof (Stamp));
  for (Attempt = 0U; Attempt < POST_ABL_MISC_WRITE_ATTEMPTS; Attempt++) {
    Status = BlkIo->WriteBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, Buf);
    if (EFI_ERROR (Status)) {
      continue;
    }
    if (BlkIo->FlushBlocks != NULL) {
      Status = BlkIo->FlushBlocks (BlkIo);
      if (EFI_ERROR (Status)) {
        continue;
      }
    }
    Status = BlkIo->ReadBlocks (BlkIo, BlkIo->Media->MediaId, Lba, BlockSize, VerifyBuf);
    if (!EFI_ERROR (Status) &&
        CompareMem (VerifyBuf + OffsetInBlock, &Stamp, sizeof (Stamp)) == 0) {
      DEBUG ((EFI_D_WARN,
              "Post-ABL boot version stamp updated at misc+0x%x (ver=%a #%u slot=%u)\n",
              PABL_VER_MISC_OFFSET,
              Stamp.VerName,
              Stamp.VerCode,
              (UINT32)Stamp.BootSlot));
      FreePool (VerifyBuf);
      FreePool (Buf);
      return EFI_SUCCESS;
    }
  }

  FreePool (VerifyBuf);
  FreePool (Buf);
  return EFI_DEVICE_ERROR;
}

BOOLEAN
IsPostAblUpdateAvailable (
  OUT CHAR8  *OutVerName OPTIONAL,
  IN  UINTN   OutVerNameSize,
  OUT UINT32 *OutVerCode OPTIONAL
  )
{
  PABL_UPDATE_HINT Hint;

  if (OutVerName != NULL && OutVerNameSize > 0) {
    OutVerName[0] = '\0';
  }
  if (OutVerCode != NULL) {
    *OutVerCode = 0U;
  }

  if (EFI_ERROR (ReadPostAblUpdateHint (&Hint))) {
    return FALSE;
  }

  if ((Hint.Flags & PABL_UPD_FLAG_ENABLED) == 0U) {
    return FALSE;
  }

  if ((Hint.LatestPablVerCode <= PABL_FB_VERSION_CODE) ||
      (Hint.DismissedVerCode >= Hint.LatestPablVerCode)) {
    return FALSE;
  }

  if (OutVerName != NULL && OutVerNameSize > 0) {
    if (Hint.LatestPablVerName[0] != '\0') {
      AsciiStrCpyS (OutVerName, OutVerNameSize, Hint.LatestPablVerName);
    } else {
      AsciiSPrint (OutVerName, OutVerNameSize, "#%u", Hint.LatestPablVerCode);
    }
  }
  if (OutVerCode != NULL) {
    *OutVerCode = Hint.LatestPablVerCode;
  }
  return TRUE;
}

VOID
DisplayBootExecutingOverlay (VOID)
{
  CONST CHAR8 *BannerMsg = PablStr (STR_BOOT_EXECUTING_BANNER);
  UINT32       ActualY = 0U;
  EFI_STATUS   Status;

  if ((BannerMsg == NULL) || (BannerMsg[0] == '\0')) {
    return;
  }

  Status = DrawCenteredBootBannerAtPct (BannerMsg,
                                        COMMON_FACTOR,
                                        BGR_WHITE,
                                        BGR_BLACK,
                                        PABL_FB_UPDATE_BANNER_Y_PCT,
                                        &ActualY);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "BootExecutingBanner: failed to draw banner (%r)\n",
            Status));
  } else {
    DEBUG ((EFI_D_WARN,
            "BootExecutingBanner: drew banner at Y=%u (%u%%)\n",
            ActualY, PABL_FB_UPDATE_BANNER_Y_PCT));
  }
}

VOID
DisplayBootUpdateHintOverlay (VOID)
{
  CHAR8      VerName[32] = "";
  UINT32     VerCode = 0U;
  CHAR8      BannerMsg[MAX_MSG_SIZE] = "";
  UINT32     ActualY = 0U;
  EFI_STATUS Status;

  if (IsPostAblUpdateAvailable (VerName, sizeof (VerName), &VerCode)) {
    AsciiSPrint (BannerMsg, sizeof (BannerMsg),
                 PablStr (STR_BOOT_UPD_BANNER_FMT),
                 VerName, VerCode);
  } else if (PABL_FB_ALWAYS_SHOW_UPDATE_PROMPT) {
    AsciiSPrint (BannerMsg, sizeof (BannerMsg),
                 PablStr (STR_BOOT_UPD_BANNER_DBG_FMT),
                 PABL_FB_VERSION_NAME,
                 (UINT32)PABL_FB_VERSION_CODE,
                 (UINT32)PABL_FB_UPDATE_BANNER_Y_PCT);
  } else {
    return;
  }

  Status = DrawCenteredBootBannerAtPct (BannerMsg,
                                        COMMON_FACTOR,
                                        BGR_YELLOW,
                                        BGR_BLACK,
                                        PABL_FB_UPDATE_BANNER_Y_PCT,
                                        &ActualY);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "BootUpdateHint: failed to draw banner (%r): %a\n",
            Status, BannerMsg));
  } else {
    DEBUG ((EFI_D_WARN,
            "BootUpdateHint: drew banner at Y=%u (%u%%): %a\n",
            ActualY, PABL_FB_UPDATE_BANNER_Y_PCT, BannerMsg));
  }
}

EFI_STATUS
RequestPostAblOneShotAction (IN UINT8 OneShotAction)
{
  return WritePostAblMiscCfg (GetPrimaryBootTarget (),
                              OneShotAction,
                              IsScreenLogDisplayEnabled (),
                              IsRecordEarlyKlogEnabled (),
                              GetUiLanguage (),
                              GetBootHwWdogMode (),
                              IsAvb2PassthroughEnabled (),
                              IsNoAvbOrangeModeEnabled (),
                              IsLicenseTermsAccepted (),
                              GetUiProfileConfig (),
                              GetColorModeConfig ());
}

EFI_STATUS
RequestPostAblFastbootOneShot (VOID)
{
  return RequestPostAblOneShotAction (POST_ABL_ONESHOT_FASTBOOT_MENU);
}

VOID
RebootToPostAblFastboot (VOID)
{
  EFI_STATUS Status = RequestPostAblFastbootOneShot ();
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "RebootToPostAblFastboot: failed to write misc flag: %r\n",
            Status));
  }
  RebootDevice (NORMAL_MODE);
}

EFI_STATUS
RebootToRecoveryCold (VOID)
{
  EFI_STATUS Status = WriteRecoveryMessage (RECOVERY_BOOT_RECOVERY);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "RebootToRecoveryCold: WriteRecoveryMessage failed: %r\n",
            Status));
    return Status;
  }
  gST->ConOut->ClearScreen (gST->ConOut);
  RebootDevice (NORMAL_MODE);
  return EFI_SUCCESS;
}

EFI_STATUS
RebootToFastbootD (VOID)
{
  EFI_STATUS Status;

  if (!IsDynamicPartitionSupport ()) {
    DEBUG ((EFI_D_ERROR,
            "RebootToFastbootD: dynamic partitions not supported\n"));
    return EFI_UNSUPPORTED;
  }

  Status = WriteRecoveryMessage (RECOVERY_BOOT_FASTBOOT);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "RebootToFastbootD: WriteRecoveryMessage failed: %r\n",
            Status));
    return Status;
  }
  gST->ConOut->ClearScreen (gST->ConOut);
  RebootDevice (NORMAL_MODE);
  return EFI_SUCCESS;
}

EFI_STATUS
RebootToAndroid (VOID)
{
  EFI_STATUS Status = RequestPostAblOneShotAction (POST_ABL_ONESHOT_ANDROID);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "RebootToAndroid: failed to write misc flag: %r\n",
            Status));
    return Status;
  }
  gST->ConOut->ClearScreen (gST->ConOut);
  RebootDevice (NORMAL_MODE);
  return EFI_SUCCESS;
}

EFI_STATUS
RebootToEsp (VOID)
{
  EFI_STATUS Status = RequestPostAblOneShotAction (POST_ABL_ONESHOT_ESP);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "RebootToEsp: failed to write misc flag: %r\n",
            Status));
    return Status;
  }
  gST->ConOut->ClearScreen (gST->ConOut);
  RebootDevice (NORMAL_MODE);
  return EFI_SUCCESS;
}
