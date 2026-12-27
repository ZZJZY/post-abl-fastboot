/* Copyright (c) 2016-2020, The Linux Foundation. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 * * Redistributions of source code must retain the above copyright
 *  notice, this list of conditions and the following disclaimer.
 *  * Redistributions in binary form must reproduce the above
 * copyright notice, this list of conditions and the following
 * disclaimer in the documentation and/or other materials provided
 *  with the distribution.
 *   * Neither the name of The Linux Foundation nor the names of its
 * contributors may be used to endorse or promote products derived
 * from this software without specific prior written permission.
 *
 * THIS SOFTWARE IS PROVIDED "AS IS" AND ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS
 * BE LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
 * CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
 * SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR
 * BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY,
 * WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE
 * OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * Changes from Qualcomm Innovation Center are provided under the following license:
 *
 * Copyright (c) 2022-2023 Qualcomm Innovation Center, Inc. All rights reserved.
 *
 *  Redistribution and use in source and binary forms, with or without
 *  modification, are permitted (subject to the limitations in the
 *  disclaimer below) provided that the following conditions are met:
 *
 *      * Redistributions of source code must retain the above copyright
 *        notice, this list of conditions and the following disclaimer.
 *
 *      * Redistributions in binary form must reproduce the above
 *        copyright notice, this list of conditions and the following
 *        disclaimer in the documentation and/or other materials provided
 *        with the distribution.
 *
 *      * Neither the name of Qualcomm Innovation Center, Inc. nor the names of its
 *        contributors may be used to endorse or promote products derived
 *        from this software without specific prior written permission.
 *
 *  NO EXPRESS OR IMPLIED LICENSES TO ANY PARTY'S PATENT RIGHTS ARE
 *  GRANTED BY THIS LICENSE. THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT
 *  HOLDERS AND CONTRIBUTORS "AS IS" AND ANY EXPRESS OR IMPLIED
 *   WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 *  MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 *  IN NO EVENT SHALL THE COPYRIGHT HOLDER OR CONTRIBUTORS BE LIABLE FOR
 *  ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 *  DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 *  GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 *  INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 *  IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 *  OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 *  IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

#include "AutoGen.h"
#include "FastbootVersionInfo.h"
#ifndef PABL_FB_VERSION_STR
#define PABL_FB_VERSION_STR __DATE__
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
#include <Library/MenuKeysDetection.h>
#include <Library/OemPlatformLib.h>
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/PartitionTableUpdate.h>
#include <Library/PrintLib.h>
#include <Library/SuperPartition.h>
#include <Library/TrailingBoot.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UpdateDeviceTree.h>
#include <Protocol/EFIChargerEx.h>
#include <Protocol/EFIPmicRtc.h>
#include <Protocol/EFIVerifiedBoot.h>
#include <Uefi.h>

#define FASTBOOT_BATTERY_REFRESH_INTERVAL_MS 30000ULL
#define PABL_MAX_PAGE_TILES                  10U
#define PABL_MAX_DEVINFO_ROWS                18U

typedef enum {
  PABL_ACCENT_INFO = 0,
  PABL_ACCENT_START,
  PABL_ACCENT_WARN,
  PABL_ACCENT_DANGER,
  PABL_ACCENT_MUTED
} PABL_TILE_ACCENT;

typedef struct {
  CHAR8            Title[64];
  CHAR8            Badge[48];
  CHAR8            Desc[256];
  PABL_TILE_ICON   Icon;
  PABL_TILE_ACCENT Accent;
  UINT32           Action;
  BOOLEAN          IsStub;
} PABL_METRO_TILE;

typedef struct {
  CHAR8  Key[64];
  CHAR8  Value[256];
  UINT32 LegacyColor;
} PABL_DEVINFO_ROW;

typedef struct {
  FASTBOOT_MENU_PAGE_ID PageId;
  FASTBOOT_MENU_PAGE_ID ParentPageId;
  MENU_MSG_INFO        *Options;
  PABL_METRO_TILE      *Tiles;
  UINT32                OptionCount;
  UINT32                SavedIndex;
} FASTBOOT_MENU_PAGE;

STATIC OPTION_MENU_INFO gMenuInfo;

STATIC MENU_MSG_INFO   mFastbootMainOptions[PABL_MAX_PAGE_TILES];
STATIC PABL_METRO_TILE mFastbootMainTiles[PABL_MAX_PAGE_TILES];

STATIC MENU_MSG_INFO   mFastbootRebootOptions[PABL_MAX_PAGE_TILES];
STATIC PABL_METRO_TILE mFastbootRebootTiles[PABL_MAX_PAGE_TILES];

STATIC MENU_MSG_INFO   mFastbootRpmbOptions[PABL_MAX_PAGE_TILES];
STATIC PABL_METRO_TILE mFastbootRpmbTiles[PABL_MAX_PAGE_TILES];

STATIC MENU_MSG_INFO   mFastbootDevInfoOptions[2];
STATIC PABL_METRO_TILE mFastbootDevInfoTiles[2];

STATIC MENU_MSG_INFO   mFastbootSettingsOptions[PABL_MAX_PAGE_TILES];
STATIC PABL_METRO_TILE mFastbootSettingsTiles[PABL_MAX_PAGE_TILES];

STATIC MENU_MSG_INFO   mFastbootDeclinedOptions[PABL_MAX_PAGE_TILES];
STATIC PABL_METRO_TILE mFastbootDeclinedTiles[PABL_MAX_PAGE_TILES];

STATIC FASTBOOT_MENU_PAGE mFastbootMenuPages[FASTBOOT_MENU_PAGE_MAX] = {
  [FASTBOOT_MENU_PAGE_MAIN] = {
    FASTBOOT_MENU_PAGE_MAIN,
    FASTBOOT_MENU_PAGE_MAIN,
    mFastbootMainOptions,
    mFastbootMainTiles,
    0U,
    0U
  },
  [FASTBOOT_MENU_PAGE_REBOOT] = {
    FASTBOOT_MENU_PAGE_REBOOT,
    FASTBOOT_MENU_PAGE_MAIN,
    mFastbootRebootOptions,
    mFastbootRebootTiles,
    0U,
    0U
  },
  [FASTBOOT_MENU_PAGE_RPMB] = {
    FASTBOOT_MENU_PAGE_RPMB,
    FASTBOOT_MENU_PAGE_MAIN,
    mFastbootRpmbOptions,
    mFastbootRpmbTiles,
    0U,
    0U
  },
  [FASTBOOT_MENU_PAGE_DEVINFO] = {
    FASTBOOT_MENU_PAGE_DEVINFO,
    FASTBOOT_MENU_PAGE_MAIN,
    mFastbootDevInfoOptions,
    mFastbootDevInfoTiles,
    0U,
    0U
  },
  [FASTBOOT_MENU_PAGE_SETTINGS] = {
    FASTBOOT_MENU_PAGE_SETTINGS,
    FASTBOOT_MENU_PAGE_MAIN,
    mFastbootSettingsOptions,
    mFastbootSettingsTiles,
    0U,
    0U
  },
  [FASTBOOT_MENU_PAGE_TERMS_DECLINED] = {
    FASTBOOT_MENU_PAGE_TERMS_DECLINED,
    FASTBOOT_MENU_PAGE_TERMS_DECLINED,
    mFastbootDeclinedOptions,
    mFastbootDeclinedTiles,
    0U,
    0U
  },
};

STATIC FASTBOOT_MENU_PAGE_ID mActiveFastbootPage = FASTBOOT_MENU_PAGE_MAIN;
STATIC FASTBOOT_MENU_PAGE_ID mReturnFastbootPage = FASTBOOT_MENU_PAGE_MAIN;
STATIC BOOLEAN               mFastbootMenuVisible = FALSE;

STATIC CHAR8           mLastBatteryRawMsg[MAX_MSG_SIZE];
STATIC UINT32          mLastBatteryFgColor = BGR_WHITE;
STATIC BOOLEAN         mLastBatteryLowWarn = FALSE;
STATIC UINT64          mLastBatteryRefreshMs = 0ULL;
STATIC BOOLEAN         mBatteryRefreshInitialized = FALSE;

STATIC CHAR8           mLastLateNightRawMsg[MAX_MSG_SIZE];
STATIC BOOLEAN         mLastLateNightShown = FALSE;
STATIC PABL_THEME_MODE mLastRenderedThemeMode = PABL_THEME_DARK;

STATIC CHAR8           mLastCurrentSlotRawMsg[MAX_MSG_SIZE];
STATIC CHAR8           mLastPrimaryBootRawMsg[MAX_MSG_SIZE];
STATIC CHAR8           mLastTrailingBootRawMsg[MAX_MSG_SIZE];
STATIC UINT32          mLastTrailingBootFgColor = BGR_WHITE;
STATIC CHAR8           mLastRegionRawMsg[MAX_MSG_SIZE];
STATIC UINT32          mLastRegionFgColor = BGR_WHITE;
STATIC CHAR8           mLastSuperRawMsg[MAX_MSG_SIZE];
STATIC UINT32          mLastSuperFgColor = BGR_WHITE;

STATIC VOID
FormatFastbootBatteryInfo (
  OUT CHAR8   *Msg,
  IN  UINTN    MsgSize,
  OUT UINT32  *FgColor,
  OUT BOOLEAN *OutIsLowWarn OPTIONAL
  )
{
  EFI_STATUS               Status;
  EFI_CHARGER_EX_PROTOCOL *ChgDetectProtocol = NULL;
  EFI_CHARGER_EX_FLASH_INFO FlashInfo = {0};
  UINT32                   BattVoltage = 0U;

  if (OutIsLowWarn != NULL) {
    *OutIsLowWarn = FALSE;
  }
  AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_BATT_UNAVAIL));
  *FgColor = BGR_YELLOW;

  Status = gBS->LocateProtocol (&gChargerExProtocolGuid, NULL,
                                (VOID **)&ChgDetectProtocol);
  if (EFI_ERROR (Status) || (ChgDetectProtocol == NULL)) {
    return;
  }

  if (ChgDetectProtocol->Revision >= CHARGER_EX_REVISION) {
    Status = ChgDetectProtocol->IsPowerOk (
        EFI_CHARGER_EX_POWER_FLASH_BATTERY_VOLTAGE_TYPE, &FlashInfo);
    if (!EFI_ERROR (Status)) {
      BOOLEAN IsOk = FlashInfo.bCanFlash &&
                     (FlashInfo.BattCurrVoltage >= FlashInfo.BattRequiredVoltage);
      AsciiSPrint (
          Msg, MsgSize,
          PablStr (STR_BATT_FLASH_FMT),
          FlashInfo.BattCurrVoltage,
          FlashInfo.BattRequiredVoltage,
          IsOk ? PablStr (STR_BATT_OK) : PablStr (STR_BATT_LOW_WARN));
      *FgColor = IsOk ? BGR_GREEN : BGR_RED;
      if (OutIsLowWarn != NULL) {
        *OutIsLowWarn = !IsOk;
      }
      return;
    }
  }

  Status = ChgDetectProtocol->GetBatteryVoltage (&BattVoltage);
  if (!EFI_ERROR (Status)) {
    AsciiSPrint (Msg, MsgSize, PablStr (STR_BATT_MV_FMT), BattVoltage);
    *FgColor = BGR_WHITE;
  }
}

STATIC BOOLEAN
FormatFastbootLateNightTip (
  OUT CHAR8 *Msg,
  IN  UINTN  MsgSize
  )
{
  UINT32 LocalHour = 0U;
  UINT32 LocalMin = 0U;

  if ((Msg == NULL) || (MsgSize == 0U)) {
    return FALSE;
  }
  Msg[0] = '\0';

  if (!PablQueryRtcLocalTime (&LocalHour, &LocalMin)) {
    return FALSE;
  }
  if (LocalHour >= 6U) {
    return FALSE;
  }

  AsciiSPrint (Msg, MsgSize, PablStr (STR_LATE_NIGHT_TIP_FMT),
               LocalHour, LocalMin);
  return TRUE;
}

STATIC VOID
FormatFastbootTrailingBootInfo (
  OUT CHAR8  *Msg,
  IN  UINTN   MsgSize,
  OUT UINT32 *FgColor
  )
{
  typedef enum {
    TB_STATE_PRESENT = 0,
    TB_STATE_ABSENT,
    TB_STATE_CORRUPT,
    TB_STATE_UNAVAILABLE
  } TB_UI_STATE;

  EFI_STATUS              Status;
  EFI_STATUS              RotStatus;
  CHAR16                  BootPartName[MAX_GPT_NAME_SIZE];
  PABL_TRAILING_BOOT_META Meta;
  NO_AVB_OEM_ROT_INFO     RotInfo;
  TB_UI_STATE             TbState = TB_STATE_UNAVAILABLE;
  CHAR8                   SizeStr[32] = "";
  CONST CHAR8            *OemSrc = "unknown";
  BOOLEAN                 OemKeyOk = FALSE;

  ZeroMem (BootPartName, sizeof (BootPartName));
  ZeroMem (&Meta, sizeof (Meta));
  ZeroMem (&RotInfo, sizeof (RotInfo));

  Status = ResolveBootPartitionForSlot (NULL, BootPartName,
                                        ARRAY_SIZE (BootPartName));
  if (!EFI_ERROR (Status)) {
    Status = ReadTrailingBootMeta (BootPartName, &Meta);
    if (!EFI_ERROR (Status)) {
      TbState = TB_STATE_PRESENT;
      if (Meta.PayloadSize >= (1024ULL * 1024ULL)) {
        UINT64 MiB = Meta.PayloadSize / (1024ULL * 1024ULL);
        UINT64 Tenths = ((Meta.PayloadSize % (1024ULL * 1024ULL)) * 10ULL) /
                        (1024ULL * 1024ULL);
        AsciiSPrint (SizeStr, sizeof (SizeStr), "%lu.%lu MiB, v%u",
                     MiB, Tenths, Meta.HeaderVersion);
      } else {
        UINT64 KiB = (Meta.PayloadSize + 1023ULL) / 1024ULL;
        AsciiSPrint (SizeStr, sizeof (SizeStr), "%lu KiB, v%u",
                     KiB, Meta.HeaderVersion);
      }
    } else if (Status == EFI_NOT_FOUND) {
      TbState = TB_STATE_ABSENT;
    } else {
      TbState = TB_STATE_CORRUPT;
    }
  } else {
    TbState = TB_STATE_UNAVAILABLE;
  }

  if (IsAvb2ModeDetected ()) {
    BOOLEAN PtOn = IsAvb2PassthroughEnabled ();
    switch (TbState) {
    case TB_STATE_PRESENT:
      AsciiSPrint (Msg, MsgSize,
                   PablStr (PtOn ? STR_TB_AVB2_PT_PRESENT_FMT
                                 : STR_TB_AVB2_BLK_PRESENT_FMT),
                   SizeStr);
      *FgColor = PtOn ? BGR_GREEN : BGR_YELLOW;
      break;
    case TB_STATE_ABSENT:
      AsciiSPrint (Msg, MsgSize, "%a",
                   PablStr (PtOn ? STR_TB_AVB2_PT_ABSENT
                                 : STR_TB_AVB2_BLK_ABSENT));
      *FgColor = BGR_YELLOW;
      break;
    case TB_STATE_CORRUPT:
      AsciiSPrint (Msg, MsgSize, "%a",
                   PablStr (PtOn ? STR_TB_AVB2_PT_CORRUPT
                                 : STR_TB_AVB2_BLK_CORRUPT));
      *FgColor = BGR_RED;
      break;
    case TB_STATE_UNAVAILABLE:
    default:
      AsciiSPrint (Msg, MsgSize, "%a",
                   PablStr (PtOn ? STR_TB_AVB2_PT_UNAVAIL
                                 : STR_TB_AVB2_BLK_UNAVAIL));
      *FgColor = BGR_YELLOW;
      break;
    }
    return;
  }

  if (IsNoAvbRealOrangeActive ()) {
    switch (TbState) {
    case TB_STATE_PRESENT:
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_ORANGE_PRESENT_FMT), SizeStr);
      *FgColor = BGR_ORANGE;
      break;
    case TB_STATE_ABSENT:
      AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_ORANGE_ABSENT));
      *FgColor = BGR_YELLOW;
      break;
    case TB_STATE_CORRUPT:
      AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_ORANGE_CORRUPT));
      *FgColor = BGR_RED;
      break;
    case TB_STATE_UNAVAILABLE:
    default:
      AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_ORANGE_UNAVAIL));
      *FgColor = BGR_YELLOW;
      break;
    }
    return;
  }

  RotStatus = InspectNoAvbOemRot (NULL, 0, &RotInfo);
  if (RotInfo.SourceName[0] != '\0') {
    OemSrc = RotInfo.SourceName;
  }
  OemKeyOk = (!EFI_ERROR (RotStatus) &&
              RotInfo.HasPublicKey &&
              RotInfo.FromOemPartition);

  switch (TbState) {
  case TB_STATE_PRESENT:
    if (!OemKeyOk) {
      if (EFI_ERROR (RotStatus) || !RotInfo.HasPublicKey) {
        AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_PRESENT_ERR_FMT), SizeStr);
      } else {
        AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_PRESENT_FALLBACK_FMT),
                     SizeStr, OemSrc);
      }
      *FgColor = BGR_RED;
    } else if (RotInfo.TrailingBootPkMatchesOem) {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_PRESENT_MATCH_FMT),
                   SizeStr, OemSrc);
      *FgColor = BGR_GREEN;
    } else if (RotInfo.HasTrailingBootAvb && (RotInfo.TrailingBootPkLen > 0)) {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_PRESENT_MISMATCH_FMT),
                   SizeStr, OemSrc);
      *FgColor = BGR_RED;
    } else {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_PRESENT_NOAVB_FMT),
                   SizeStr, OemSrc);
      *FgColor = BGR_RED;
    }
    break;
  case TB_STATE_ABSENT:
    if (!OemKeyOk) {
      if (EFI_ERROR (RotStatus) || !RotInfo.HasPublicKey) {
        AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_ABSENT_ERR));
      } else {
        AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_ABSENT_FALLBACK_FMT), OemSrc);
      }
      *FgColor = BGR_RED;
    } else {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_ABSENT_READY_FMT), OemSrc);
      *FgColor = BGR_YELLOW;
    }
    break;
  case TB_STATE_CORRUPT:
    if (!OemKeyOk) {
      if (EFI_ERROR (RotStatus) || !RotInfo.HasPublicKey) {
        AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_CORRUPT_ERR));
      } else {
        AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_CORRUPT_FALLBACK_FMT), OemSrc);
      }
    } else {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_CORRUPT_READY_FMT), OemSrc);
    }
    *FgColor = BGR_RED;
    break;
  case TB_STATE_UNAVAILABLE:
  default:
    if (!OemKeyOk) {
      if (EFI_ERROR (RotStatus) || !RotInfo.HasPublicKey) {
        AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_TB_UNAVAIL_ERR));
      } else {
        AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_UNAVAIL_FALLBACK_FMT), OemSrc);
      }
      *FgColor = BGR_RED;
    } else {
      AsciiSPrint (Msg, MsgSize, PablStr (STR_TB_UNAVAIL_READY_FMT), OemSrc);
      *FgColor = BGR_YELLOW;
    }
    break;
  }
}

STATIC UINT32
MapOemUiColor (IN OEM_UI_COLOR Color)
{
  switch (Color) {
  case OEM_UI_COLOR_YELLOW:
    return BGR_YELLOW;
  case OEM_UI_COLOR_RED:
    return BGR_RED;
  case OEM_UI_COLOR_GREEN:
    return BGR_GREEN;
  case OEM_UI_COLOR_CYAN:
    return BGR_CYAN;
  case OEM_UI_COLOR_WHITE:
  default:
    return BGR_WHITE;
  }
}

STATIC VOID
FormatFastbootSuperInfo (
  OUT CHAR8  *Msg,
  IN  UINTN   MsgSize,
  OUT UINT32 *FgColor,
  IN  BOOLEAN ForceRefresh
  )
{
  EFI_STATUS                  Status;
  CONST SUPER_PARTITION_STATE *State = NULL;
  CONST CHAR8                 *SlotStr;
  CHAR8                       ShortReason[48];

  AsciiSPrint (Msg, MsgSize, "%a", PablStr (STR_SUPER_UNAVAIL));
  *FgColor = BGR_YELLOW;

  Status = InspectSuperPartitionState (ForceRefresh, &State);
  if (EFI_ERROR (Status) || (State == NULL)) {
    return;
  }

  SlotStr = (State->ActiveSlotSuffix[0] != '\0')
                ? State->ActiveSlotSuffix
                : PablStr (STR_INFO_NON_AB);

  if (State->Healthy) {
    if (State->VabUnmergedCount > 0U) {
      AsciiSPrint (Msg, MsgSize,
                   PablStr (STR_SUPER_HEALTHY_VAB_FMT),
                   SlotStr, State->PartitionCount,
                   SuperSnapshotStatusToString (State->SnapshotMergeStatus));
      *FgColor = BGR_YELLOW;
    } else {
      AsciiSPrint (Msg, MsgSize,
                   PablStr (STR_SUPER_HEALTHY_FMT),
                   SlotStr, State->PartitionCount);
      *FgColor = BGR_GREEN;
    }
    return;
  }

  AsciiStrnCpyS (ShortReason, sizeof (ShortReason),
                 (State->SummaryReason[0] != '\0')
                     ? State->SummaryReason
                     : "unhealthy",
                 sizeof (ShortReason) - 1U);
  if (AsciiStrLen (State->SummaryReason) >= sizeof (ShortReason)) {
    AsciiStrCpyS (ShortReason + sizeof (ShortReason) - 4U, 4U, "...");
  }

  AsciiSPrint (Msg, MsgSize, PablStr (STR_SUPER_UNHEALTHY_FMT), ShortReason);
  *FgColor = BGR_RED;
}

STATIC VOID
AppendFormattedDevInfoRow (
  OUT    PABL_DEVINFO_ROW *Rows,
  IN OUT UINT32           *InOutCount,
  IN     CONST CHAR8      *RawLine,
  IN     UINT32            LegacyColor
  )
{
  PABL_DEVINFO_ROW *Dst;
  CONST CHAR8      *Sep;

  if ((Rows == NULL) || (InOutCount == NULL) ||
      (*InOutCount >= PABL_MAX_DEVINFO_ROWS) ||
      (RawLine == NULL) || (RawLine[0] == '\0')) {
    return;
  }

  Dst = &Rows[*InOutCount];
  ZeroMem (Dst, sizeof (*Dst));
  Dst->LegacyColor = LegacyColor;

  Sep = AsciiStrStr (RawLine, " - ");
  if (Sep != NULL) {
    UINTN KeyLen = (UINTN)(Sep - RawLine);
    if (KeyLen >= sizeof (Dst->Key)) {
      KeyLen = sizeof (Dst->Key) - 1U;
    }
    AsciiStrnCpyS (Dst->Key, sizeof (Dst->Key), RawLine, KeyLen);
    AsciiStrnCpyS (Dst->Value, sizeof (Dst->Value), Sep + 3,
                   sizeof (Dst->Value) - 1U);
  } else {
    AsciiStrnCpyS (Dst->Key, sizeof (Dst->Key), PablStr (STR_INFO_TITLE),
                   sizeof (Dst->Key) - 1U);
    AsciiStrnCpyS (Dst->Value, sizeof (Dst->Value), RawLine,
                   sizeof (Dst->Value) - 1U);
  }

  (*InOutCount)++;
}

STATIC VOID
CollectFastbootDeviceInfoRows (
  OUT PABL_DEVINFO_ROW *Rows,
  OUT UINT32           *OutCount,
  IN  BOOLEAN           ForceSuperRefresh
  )
{
  UINT32       Count = 0U;
  CHAR8        LineBuf[MAX_MSG_SIZE];
  CHAR8        StrTemp[MAX_RSP_SIZE];
  CHAR8        StrTemp1[MAX_RSP_SIZE];
  CHAR8        SlotSuffix[MAX_GPT_NAME_SIZE];
  UINT32       FgColor;
  OEM_UI_COLOR OemColor;
  BOOLEAN      IsLowBatt = FALSE;

  if (OutCount != NULL) {
    *OutCount = 0U;
  }
  if (Rows == NULL) {
    return;
  }

  /* Product Name */
  AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_PRODUCT_FMT),
               (CONST CHAR8 *)FixedPcdGetPtr (PcdABLProduct));
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);

  /* Variant */
  ZeroMem (StrTemp, sizeof (StrTemp));
  ZeroMem (StrTemp1, sizeof (StrTemp1));
  BoardHwPlatformName (StrTemp, sizeof (StrTemp));
  GetRootDeviceType (StrTemp1, sizeof (StrTemp1));
  AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_VARIANT_FMT),
               StrTemp, StrTemp1);
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);

  /* PABL-FB Version */
  {
    CHAR8  UpdVerName[32] = "";
    UINT32 UpdVerCode = 0U;
    if (IsPostAblUpdateAvailable (UpdVerName, sizeof (UpdVerName), &UpdVerCode)) {
      AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_VERSION_UPD_FMT),
                   PABL_FB_VERSION_STR, UpdVerName, UpdVerCode);
      AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_YELLOW);
    } else {
      AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_VERSION_FMT),
                   PABL_FB_VERSION_STR);
      AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);
    }
  }

  /* Optional OEM Build Display ID */
  if (OemPlatformFormatBuildDisplayIdLine (GetOemBootOps (),
                                           LineBuf, sizeof (LineBuf))) {
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);
  }

  /* Primary Serial / GSN */
  ZeroMem (StrTemp, sizeof (StrTemp));
  BoardSerialNum (StrTemp, MAX_RSP_SIZE);
  OemPlatformFormatSerialLine (StrTemp, LineBuf, sizeof (LineBuf));
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);

  /* Optional Secondary Serial / PSN */
  if (OemPlatformFormatSecondarySerialLine (GetOemBootOps (),
                                            LineBuf, sizeof (LineBuf))) {
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);
  }

  /* Secure Boot & Device State (gated on PcdPablNoAvbSupported) */
  if (FixedPcdGetBool (PcdPablNoAvbSupported)) {
    AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_SECURE_BOOT_FMT),
                 IsSecureBootEnabled () ? PablStr (STR_INFO_YES)
                                        : PablStr (STR_INFO_NO));
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);

    AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_DEVICE_STATE_FMT),
                 IsUnlocked () ? PablStr (STR_INFO_UNLOCKED)
                               : PablStr (STR_INFO_LOCKED));
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf,
                               IsUnlocked () ? BGR_RED : BGR_GREEN);
  }

  /* Current Slot */
  ZeroMem (SlotSuffix, sizeof (SlotSuffix));
  UnicodeStrToAsciiStrS (GetCurrentSlotSuffix ().Suffix,
                         SlotSuffix, sizeof (SlotSuffix));
  AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_CURRENT_SLOT_FMT),
               (SlotSuffix[0] != '\0') ? SlotSuffix : PablStr (STR_INFO_NON_AB));
  AsciiStrCpyS (mLastCurrentSlotRawMsg, sizeof (mLastCurrentSlotRawMsg), LineBuf);
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_WHITE);

  /* Primary Boot OS */
  AsciiSPrint (LineBuf, sizeof (LineBuf), PablStr (STR_INFO_PRIMARY_OS_FMT),
               GetPrimaryBootTargetDisplayName (GetPrimaryBootTarget ()));
  AsciiStrCpyS (mLastPrimaryBootRawMsg, sizeof (mLastPrimaryBootRawMsg), LineBuf);
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_CYAN);

  /* Trailing Boot */
  FgColor = BGR_WHITE;
  FormatFastbootTrailingBootInfo (LineBuf, sizeof (LineBuf), &FgColor);
  AsciiStrCpyS (mLastTrailingBootRawMsg, sizeof (mLastTrailingBootRawMsg), LineBuf);
  mLastTrailingBootFgColor = FgColor;
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, FgColor);

  /* Optional OEM Region */
  OemColor = OEM_UI_COLOR_WHITE;
  if (OemPlatformFormatRegionLine (GetOemBootOps (), LineBuf, sizeof (LineBuf),
                                   &OemColor)) {
    FgColor = MapOemUiColor (OemColor);
    AsciiStrCpyS (mLastRegionRawMsg, sizeof (mLastRegionRawMsg), LineBuf);
    mLastRegionFgColor = FgColor;
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf, FgColor);
  }

  /* Super Partition */
  FgColor = BGR_WHITE;
  FormatFastbootSuperInfo (LineBuf, sizeof (LineBuf), &FgColor, ForceSuperRefresh);
  AsciiStrCpyS (mLastSuperRawMsg, sizeof (mLastSuperRawMsg), LineBuf);
  mLastSuperFgColor = FgColor;
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, FgColor);

  /* Battery Voltage */
  FgColor = BGR_WHITE;
  FormatFastbootBatteryInfo (LineBuf, sizeof (LineBuf), &FgColor, &IsLowBatt);
  AsciiStrCpyS (mLastBatteryRawMsg, sizeof (mLastBatteryRawMsg), LineBuf);
  mLastBatteryFgColor = FgColor;
  mLastBatteryLowWarn = IsLowBatt;
  mLastBatteryRefreshMs = GetTimerCountms ();
  mBatteryRefreshInitialized = TRUE;
  AppendFormattedDevInfoRow (Rows, &Count, LineBuf, FgColor);

  /* Late-night tip */
  if (FormatFastbootLateNightTip (LineBuf, sizeof (LineBuf))) {
    AsciiStrCpyS (mLastLateNightRawMsg, sizeof (mLastLateNightRawMsg), LineBuf);
    mLastLateNightShown = TRUE;
    AppendFormattedDevInfoRow (Rows, &Count, LineBuf, BGR_LIGHTBLUE);
  } else {
    mLastLateNightRawMsg[0] = '\0';
    mLastLateNightShown = FALSE;
  }

  if (OutCount != NULL) {
    *OutCount = Count;
  }
}

STATIC VOID
AddPageTile (
  IN OUT FASTBOOT_MENU_PAGE *Page,
  IN OUT UINT32             *InOutCount,
  IN     CONST CHAR8        *Title,
  IN     CONST CHAR8        *Badge,
  IN     CONST CHAR8        *Desc,
  IN     PABL_TILE_ICON      Icon,
  IN     PABL_TILE_ACCENT    Accent,
  IN     UINT32              Action,
  IN     BOOLEAN             IsStub
  )
{
  UINT32           Idx;
  PABL_METRO_TILE *Tile;
  MENU_MSG_INFO   *Opt;

  if ((Page == NULL) || (InOutCount == NULL) ||
      (*InOutCount >= PABL_MAX_PAGE_TILES)) {
    return;
  }

  Idx = *InOutCount;
  Tile = &Page->Tiles[Idx];
  Opt = &Page->Options[Idx];

  ZeroMem (Tile, sizeof (*Tile));
  ZeroMem (Opt, sizeof (*Opt));

  AsciiStrnCpyS (Tile->Title, sizeof (Tile->Title),
                 (Title != NULL) ? Title : "", sizeof (Tile->Title) - 1U);
  AsciiStrnCpyS (Tile->Badge, sizeof (Tile->Badge),
                 (Badge != NULL) ? Badge : "", sizeof (Tile->Badge) - 1U);
  AsciiStrnCpyS (Tile->Desc, sizeof (Tile->Desc),
                 (Desc != NULL) ? Desc : "", sizeof (Tile->Desc) - 1U);
  Tile->Icon = Icon;
  Tile->Accent = Accent;
  Tile->Action = Action;
  Tile->IsStub = IsStub;

  AsciiStrnCpyS (Opt->Msg, sizeof (Opt->Msg),
                 Tile->Title, sizeof (Opt->Msg) - 1U);
  Opt->ScaleFactorType = BIG_FACTOR;
  Opt->FgColor = BGR_WHITE;
  Opt->BgColor = BGR_BLACK;
  Opt->Attribute = OPTION_ITEM;
  Opt->Location = 0U;
  Opt->Action = Action;

  (*InOutCount)++;
}

STATIC VOID
InitFastbootMainPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_MAIN];
  UINT32              Count = 0U;
  CONST CHAR8        *TargetName;
  CHAR8               DescBuf[256];

  ZeroMem (mFastbootMainOptions, sizeof (mFastbootMainOptions));
  ZeroMem (mFastbootMainTiles, sizeof (mFastbootMainTiles));

  TargetName = GetPrimaryBootTargetDisplayName (GetPrimaryBootTarget ());
  AsciiSPrint (DescBuf, sizeof (DescBuf), PablStr (STR_GUI_DESC_START_FMT),
               TargetName);
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_TILE_START),
               TargetName,
               DescBuf,
               PABL_ICON_PLAY,
               PABL_ACCENT_START,
               RESTART,
               FALSE);

  AddPageTile (Page, &Count,
               PablStr (STR_GUI_TILE_REBOOT),
               PablStr (STR_GUI_BADGE_SUBMENU),
               PablStr (STR_GUI_DESC_REBOOT),
               PABL_ICON_REBOOT,
               PABL_ACCENT_INFO,
               FASTBOOT_SUBMENU_REBOOT,
               FALSE);

  if (FixedPcdGetBool (PcdPablNoAvbSupported)) {
    AddPageTile (Page, &Count,
                 PablStr (STR_GUI_TILE_RPMB),
                 PablStr (STR_GUI_BADGE_SUBMENU),
                 PablStr (STR_GUI_DESC_RPMB),
                 PABL_ICON_SHIELD,
                 PABL_ACCENT_WARN,
                 FASTBOOT_SUBMENU_RPMB,
                 FALSE);
  }

  AddPageTile (Page, &Count,
               PablStr (STR_GUI_TILE_DEVINFO),
               PablStr (STR_GUI_BADGE_VIEW),
               PablStr (STR_GUI_DESC_DEVINFO),
               PABL_ICON_INFO,
               PABL_ACCENT_INFO,
               FASTBOOT_SUBMENU_DEVINFO,
               FALSE);

  AddPageTile (Page, &Count,
               PablStr (STR_GUI_TILE_SETTINGS),
               PablStr (STR_GUI_BADGE_SUBMENU),
               PablStr (STR_GUI_DESC_SETTINGS),
               PABL_ICON_SETTINGS,
               PABL_ACCENT_INFO,
               FASTBOOT_SUBMENU_SETTINGS,
               FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
InitFastbootRebootPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_REBOOT];
  UINT32              Count = 0U;

  ZeroMem (mFastbootRebootOptions, sizeof (mFastbootRebootOptions));
  ZeroMem (mFastbootRebootTiles, sizeof (mFastbootRebootTiles));

  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_PABL),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_PABL),
               PABL_ICON_REBOOT, PABL_ACCENT_INFO, REBOOT_POST_ABL_FASTBOOT, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_BL),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_BL),
               PABL_ICON_CHIP, PABL_ACCENT_WARN, FASTBOOT, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_REC),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_REC),
               PABL_ICON_REBOOT, PABL_ACCENT_WARN, REBOOT_RECOVERY, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_FBD),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_FBD),
               PABL_ICON_CHIP, PABL_ACCENT_WARN, REBOOT_FASTBOOTD, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_AND),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_AND),
               PABL_ICON_PLAY, PABL_ACCENT_START, REBOOT_ANDROID, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_ESP),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_ESP),
               PABL_ICON_PLAY, PABL_ACCENT_INFO, REBOOT_ESP, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_EDL),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_EDL),
               PABL_ICON_WARN, PABL_ACCENT_DANGER, REBOOT_EDL, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_REB_OFF),
               PablStr (STR_GUI_BADGE_ACTION), PablStr (STR_GUI_DESC_REB_OFF),
               PABL_ICON_POWER, PABL_ACCENT_MUTED, POWEROFF, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_GUI_TILE_BACK),
               PablStr (STR_GUI_BADGE_BACK), PablStr (STR_GUI_DESC_BACK),
               PABL_ICON_BACK, PABL_ACCENT_INFO, FASTBOOT_SUBMENU_BACK, FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
InitFastbootRpmbPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_RPMB];
  UINT32              Count = 0U;
  UINT32              AllowUnlock = 0U;
  CHAR8               DescBuf[256];
  CONST CHAR8        *OemStateStr;

  ZeroMem (mFastbootRpmbOptions, sizeof (mFastbootRpmbOptions));
  ZeroMem (mFastbootRpmbTiles, sizeof (mFastbootRpmbTiles));

  if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
    AddPageTile (Page, &Count, PablStr (STR_GUI_TILE_BACK),
                 PablStr (STR_GUI_BADGE_BACK), PablStr (STR_GUI_DESC_BACK),
                 PABL_ICON_BACK, PABL_ACCENT_INFO, FASTBOOT_SUBMENU_BACK, FALSE);
    Page->OptionCount = Count;
    return;
  }

  AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_ROLLBACK),
               PablStr (STR_GUI_BADGE_CONFIRM),
               PablStr (STR_GUI_DESC_RPMB_ROLLBACK),
               PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
               RPMB_RESET_ROLLBACK, FALSE);

  if (OemPlatformSupportsRpmbRegionToggle ()) {
    AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_REGION),
                 PablStr (STR_GUI_BADGE_CONFIRM),
                 PablStr (STR_GUI_DESC_RPMB_REGION),
                 PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
                 RPMB_TOGGLE_REGION, FALSE);
  }

  if (EFI_ERROR (ReadAllowUnlockFlag (&AllowUnlock))) {
    AllowUnlock = 0U;
  }
  OemStateStr = (AllowUnlock != 0U) ? PablStr (STR_GUI_BADGE_ON)
                                    : PablStr (STR_GUI_BADGE_OFF);
  AsciiSPrint (DescBuf, sizeof (DescBuf), PablStr (STR_GUI_DESC_RPMB_OEM_FMT),
               OemStateStr);
  AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_OEM_SW),
               OemStateStr, DescBuf,
               PABL_ICON_SHIELD,
               (AllowUnlock != 0U) ? PABL_ACCENT_START : PABL_ACCENT_WARN,
               RPMB_TOGGLE_OEM_UNLOCK, FALSE);

  if (IsUnlocked ()) {
    AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_LOCK_BL),
                 PablStr (STR_GUI_BADGE_CONFIRM),
                 PablStr (STR_GUI_DESC_RPMB_LBL),
                 PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
                 RPMB_LOCK_BOOTLOADER, FALSE);
  } else {
    AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_UNLOCK_BL),
                 PablStr (STR_GUI_BADGE_CONFIRM),
                 PablStr (STR_GUI_DESC_RPMB_UBL),
                 PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
                 RPMB_UNLOCK_BOOTLOADER, FALSE);
  }

  if (IsUnlockCritical ()) {
    AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_LOCK_CRIT),
                 PablStr (STR_GUI_BADGE_CONFIRM),
                 PablStr (STR_GUI_DESC_RPMB_LCRIT),
                 PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
                 RPMB_LOCK_CRITICAL, FALSE);
  } else {
    AddPageTile (Page, &Count, PablStr (STR_GUI_RPMB_UNLOCK_CRIT),
                 PablStr (STR_GUI_BADGE_CONFIRM),
                 PablStr (STR_GUI_DESC_RPMB_UCRIT),
                 PABL_ICON_SHIELD, PABL_ACCENT_DANGER,
                 RPMB_UNLOCK_CRITICAL, FALSE);
  }

  AddPageTile (Page, &Count, PablStr (STR_GUI_TILE_BACK),
               PablStr (STR_GUI_BADGE_BACK), PablStr (STR_GUI_DESC_BACK),
               PABL_ICON_BACK, PABL_ACCENT_INFO, FASTBOOT_SUBMENU_BACK, FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
InitFastbootDevInfoPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_DEVINFO];
  UINT32              Count = 0U;

  ZeroMem (mFastbootDevInfoOptions, sizeof (mFastbootDevInfoOptions));
  ZeroMem (mFastbootDevInfoTiles, sizeof (mFastbootDevInfoTiles));

  AddPageTile (Page, &Count, PablStr (STR_GUI_BTN_BACK_MAIN),
               PablStr (STR_GUI_BADGE_BACK), PablStr (STR_GUI_DESC_BACK),
               PABL_ICON_BACK, PABL_ACCENT_INFO, FASTBOOT_SUBMENU_BACK, FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
InitFastbootSettingsPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_SETTINGS];
  UINT32              Count = 0U;
  CONST CHAR8        *TargetName;
  CHAR8               DescBuf[256];
  UINT32              RtcHour = 0U;
  UINT32              RtcMin = 0U;
  BOOLEAN             IsLightNow = FALSE;

  ZeroMem (mFastbootSettingsOptions, sizeof (mFastbootSettingsOptions));
  ZeroMem (mFastbootSettingsTiles, sizeof (mFastbootSettingsTiles));

  /* 1. Primary Boot OS */
  TargetName = GetPrimaryBootTargetDisplayName (GetPrimaryBootTarget ());
  AsciiSPrint (DescBuf, sizeof (DescBuf),
               PablStr (STR_GUI_DESC_SET_PRIMARY_FMT), TargetName);
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_SET_PRIMARY_OS),
               TargetName,
               DescBuf,
               PABL_ICON_PLAY,
               PABL_ACCENT_START,
               TOGGLE_PRIMARY_OS,
               FALSE);

  /* 2. UI Language */
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_SET_LANG),
               PablStr (STR_GUI_BADGE_LANG_VAL),
               PablStr (STR_GUI_DESC_SET_LANG),
               PABL_ICON_LANG,
               PABL_ACCENT_INFO,
               TOGGLE_UI_LANGUAGE,
               FALSE);

  /* 3. Conditional AVB2 Passthrough or NO_AVB ORANGE */
  if (FixedPcdGetBool (PcdPablNoAvbSupported)) {
    if (IsAvb2ModeDetected ()) {
      BOOLEAN PtOn = IsAvb2PassthroughEnabled ();
      CONST CHAR8 *PtBadge = PtOn ? PablStr (STR_GUI_BADGE_ON)
                                  : PablStr (STR_GUI_BADGE_OFF);
      AsciiSPrint (DescBuf, sizeof (DescBuf),
                   PablStr (STR_GUI_DESC_SET_AVB2_FMT), PtBadge);
      AddPageTile (Page, &Count,
                   PablStr (STR_GUI_SET_AVB2_PT),
                   PtBadge,
                   DescBuf,
                   PABL_ICON_SHIELD,
                   PtOn ? PABL_ACCENT_START : PABL_ACCENT_WARN,
                   TOGGLE_AVB2_PASSTHROUGH,
                   FALSE);
    } else if (IsNoAvbRealOrangeEligible ()) {
      BOOLEAN OraOn = IsNoAvbOrangeModeEnabled ();
      CONST CHAR8 *OraBadge = OraOn ? PablStr (STR_GUI_BADGE_ON)
                                    : PablStr (STR_GUI_BADGE_OFF);
      AsciiSPrint (DescBuf, sizeof (DescBuf),
                   PablStr (STR_GUI_DESC_SET_NOAVB_ORA_FMT), OraBadge);
      AddPageTile (Page, &Count,
                   PablStr (STR_GUI_SET_NOAVB_ORA),
                   OraBadge,
                   DescBuf,
                   PABL_ICON_SHIELD,
                   OraOn ? PABL_ACCENT_START : PABL_ACCENT_WARN,
                   TOGGLE_NOAVB_ORANGE,
                   FALSE);
    }
  }

  /* 4. User Agreement (Placeholder stub without handler) */
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_SET_USER_AGREEMENT),
               PablStr (STR_GUI_BADGE_STUB),
               PablStr (STR_GUI_DESC_SET_AGREEMENT_STUB),
               PABL_ICON_DOC,
               PABL_ACCENT_MUTED,
               NOACTION,
               TRUE);

  /* 5. Color Mode (Placeholder stub without handler) */
  if (PablQueryRtcLocalTime (&RtcHour, &RtcMin) &&
      (RtcHour >= 7U) && (RtcHour < 18U)) {
    IsLightNow = TRUE;
  }
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_SET_COLOR_MODE),
               IsLightNow ? PablStr (STR_GUI_BADGE_COLOR_AUTO_LIGHT)
                          : PablStr (STR_GUI_BADGE_COLOR_AUTO_DARK),
               PablStr (STR_GUI_DESC_SET_COLOR_STUB),
               PABL_ICON_THEME,
               PABL_ACCENT_MUTED,
               NOACTION,
               TRUE);

  /* 6. Back */
  AddPageTile (Page, &Count,
               PablStr (STR_GUI_TILE_BACK),
               PablStr (STR_GUI_BADGE_BACK),
               PablStr (STR_GUI_DESC_BACK),
               PABL_ICON_BACK,
               PABL_ACCENT_INFO,
               FASTBOOT_SUBMENU_BACK,
               FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
InitFastbootDeclinedPage (VOID)
{
  FASTBOOT_MENU_PAGE *Page = &mFastbootMenuPages[FASTBOOT_MENU_PAGE_TERMS_DECLINED];
  UINT32              Count = 0U;

  ZeroMem (mFastbootDeclinedOptions, sizeof (mFastbootDeclinedOptions));
  ZeroMem (mFastbootDeclinedTiles, sizeof (mFastbootDeclinedTiles));

  AddPageTile (Page, &Count, PablStr (STR_MENU_DECLINED_REBOOT),
               "", "", PABL_ICON_REBOOT, PABL_ACCENT_INFO, REBOOT_NORMAL, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_MENU_DECLINED_REREAD),
               "", "", PABL_ICON_DOC, PABL_ACCENT_INFO, REREAD_LICENSE_TERMS, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_MENU_DECLINED_POWEROFF),
               "", "", PABL_ICON_POWER, PABL_ACCENT_MUTED, POWEROFF, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_MENU_TOGGLE_LANG),
               "", "", PABL_ICON_LANG, PABL_ACCENT_INFO, TOGGLE_UI_LANGUAGE_VOLATILE, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_MENU_REBOOT_BOOTLOADER),
               "", "", PABL_ICON_CHIP, PABL_ACCENT_WARN, FASTBOOT, FALSE);
  AddPageTile (Page, &Count, PablStr (STR_MENU_REBOOT_EDL),
               "", "", PABL_ICON_WARN, PABL_ACCENT_DANGER, REBOOT_EDL, FALSE);

  Page->OptionCount = Count;
}

STATIC VOID
RebuildAllFastbootPages (VOID)
{
  InitFastbootMainPage ();
  InitFastbootRebootPage ();
  InitFastbootRpmbPage ();
  InitFastbootDevInfoPage ();
  InitFastbootSettingsPage ();
  InitFastbootDeclinedPage ();
}

STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL
ResolveTileAccentColor (
  IN CONST PABL_THEME_PALETTE *Theme,
  IN PABL_TILE_ACCENT          Accent
  )
{
  switch (Accent) {
  case PABL_ACCENT_START:
    return Theme->SemanticOk;
  case PABL_ACCENT_WARN:
    return Theme->SemanticWarn;
  case PABL_ACCENT_DANGER:
    return Theme->SemanticErr;
  case PABL_ACCENT_MUTED:
    return Theme->TextMuted;
  case PABL_ACCENT_INFO:
  default:
    return Theme->SemanticInfo;
  }
}

STATIC INT32
DrawMainMenuStatusAndAlerts (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            TopY
  )
{
  INT32        ContentW = (INT32)Ctx->ScreenW - (Ctx->MarginX * 2);
  INT32        LineH    = (INT32)PablCanvasLineHeight (Ctx->FontSmallPx);
  INT32        PadX     = 10;
  INT32        PadY     = 6;
  INT32        CurY     = TopY;
  CONST CHAR8 *Model    = (CONST CHAR8 *)FixedPcdGetPtr (PcdSmbiosSystemModel);
  CONST CHAR8 *Product  = (CONST CHAR8 *)FixedPcdGetPtr (PcdABLProduct);
  CHAR8        SlotSuffix[MAX_GPT_NAME_SIZE];
  CHAR8        SummaryBuf[MAX_MSG_SIZE];
  CHAR8        BattMsg[MAX_MSG_SIZE];
  CHAR8        LateMsg[MAX_MSG_SIZE];
  CHAR8        UpdName[32] = "";
  UINT32       UpdCode = 0U;
  UINT32       BattFg = BGR_WHITE;
  BOOLEAN      IsLowBatt = FALSE;

  if ((Model == NULL) || (Model[0] == '\0')) {
    Model = Product;
  }
  ZeroMem (SlotSuffix, sizeof (SlotSuffix));
  UnicodeStrToAsciiStrS (GetCurrentSlotSuffix ().Suffix,
                         SlotSuffix, sizeof (SlotSuffix));

  if (FixedPcdGetBool (PcdPablNoAvbSupported)) {
    AsciiSPrint (
        SummaryBuf,
        sizeof (SummaryBuf),
        PablStr (STR_GUI_STATUS_BAR_FMT),
        Product,
        Model,
        (SlotSuffix[0] != '\0') ? SlotSuffix : PablStr (STR_INFO_NON_AB),
        IsUnlocked () ? PablStr (STR_INFO_UNLOCKED) : PablStr (STR_INFO_LOCKED),
        PABL_FB_VERSION_NAME);
  } else {
    AsciiSPrint (
        SummaryBuf,
        sizeof (SummaryBuf),
        PablStr (STR_GUI_STATUS_BAR_NOAVB_OFF_FMT),
        Product,
        Model,
        (SlotSuffix[0] != '\0') ? SlotSuffix : PablStr (STR_INFO_NON_AB),
        PABL_FB_VERSION_NAME);
  }

  /* Compact Breed status summary bar */
  {
    INT32 BoxH = LineH + (PadY * 2);
    PablCanvasDrawBox (Ctx, Ctx->MarginX, CurY, ContentW, BoxH,
                       Ctx->Theme.CardBg, Ctx->Theme.BorderNormal,
                       Ctx->BorderThin);
    PablCanvasDrawTextEllipsis (Ctx, Ctx->MarginX + PadX, CurY + PadY,
                                ContentW - (PadX * 2), SummaryBuf,
                                Ctx->FontSmallPx, FALSE,
                                Ctx->Theme.TextSecondary);
    CurY += BoxH + 6;
  }

  /* Refresh cached battery & late-night states for live main-screen alerts */
  FormatFastbootBatteryInfo (BattMsg, sizeof (BattMsg), &BattFg, &IsLowBatt);
  AsciiStrCpyS (mLastBatteryRawMsg, sizeof (mLastBatteryRawMsg), BattMsg);
  mLastBatteryFgColor = BattFg;
  mLastBatteryLowWarn = IsLowBatt;
  mLastBatteryRefreshMs = GetTimerCountms ();
  mBatteryRefreshInitialized = TRUE;

  if (IsLowBatt) {
    INT32 BoxH = LineH + (PadY * 2);
    PablCanvasDrawBox (Ctx, Ctx->MarginX, CurY, ContentW, BoxH,
                       Ctx->Theme.AlertDangerHdrBg, Ctx->Theme.AlertDangerBorder,
                       Ctx->BorderThin);
    PablCanvasFillRect (Ctx, Ctx->MarginX, CurY, Ctx->BorderStrong * 2, BoxH,
                        Ctx->Theme.SemanticErr);
    PablCanvasDrawTextEllipsis (Ctx, Ctx->MarginX + (Ctx->BorderStrong * 2) + PadX,
                                CurY + PadY,
                                ContentW - (PadX * 2) - (Ctx->BorderStrong * 2),
                                BattMsg, Ctx->FontSmallPx, TRUE,
                                Ctx->Theme.SemanticErr);
    CurY += BoxH + 6;
  } else if (IsPostAblUpdateAvailable (UpdName, sizeof (UpdName), &UpdCode)) {
    CHAR8 UpdAlert[MAX_MSG_SIZE];
    INT32 BoxH = LineH + (PadY * 2);
    AsciiSPrint (UpdAlert, sizeof (UpdAlert), PablStr (STR_GUI_ALERT_UPD_FMT),
                 UpdName, UpdCode);
    PablCanvasDrawBox (Ctx, Ctx->MarginX, CurY, ContentW, BoxH,
                       Ctx->Theme.AlertWarnBg, Ctx->Theme.AlertWarnBorder,
                       Ctx->BorderThin);
    PablCanvasDrawTextEllipsis (Ctx, Ctx->MarginX + PadX, CurY + PadY,
                                ContentW - (PadX * 2), UpdAlert,
                                Ctx->FontSmallPx, TRUE,
                                Ctx->Theme.SemanticWarn);
    CurY += BoxH + 6;
  }

  if (FormatFastbootLateNightTip (LateMsg, sizeof (LateMsg))) {
    INT32 BoxH = LineH + (PadY * 2);
    AsciiStrCpyS (mLastLateNightRawMsg, sizeof (mLastLateNightRawMsg), LateMsg);
    mLastLateNightShown = TRUE;
    PablCanvasDrawBox (Ctx, Ctx->MarginX, CurY, ContentW, BoxH,
                       Ctx->Theme.CardBg, Ctx->Theme.SemanticInfo,
                       Ctx->BorderThin);
    PablCanvasDrawTextEllipsis (Ctx, Ctx->MarginX + PadX, CurY + PadY,
                                ContentW - (PadX * 2), LateMsg,
                                Ctx->FontSmallPx, FALSE,
                                Ctx->Theme.SemanticInfo);
    CurY += BoxH + 6;
  } else {
    mLastLateNightRawMsg[0] = '\0';
    mLastLateNightShown = FALSE;
  }

  return CurY;
}

STATIC VOID
RenderSingleMetroTile (
  IN OUT PABL_CANVAS_CTX       *Ctx,
  IN     CONST PABL_METRO_TILE *Tile,
  IN     UINT32                 IndexZeroBased,
  IN     BOOLEAN                Focused,
  IN     INT32                  X,
  IN     INT32                  Y,
  IN     INT32                  W,
  IN     INT32                  H
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Bg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Border;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AccentCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TitleCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SubCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillText;
  INT32                         Thick;
  INT32                         AccentH;
  INT32                         Pad;
  INT32                         IconSz;
  INT32                         PillH;
  INT32                         TitleTopY;
  INT32                         TitleMaxH;
  CHAR8                         IdxStr[12];

  AccentCol = ResolveTileAccentColor (&Ctx->Theme, Tile->Accent);

  if (Focused) {
    if (Tile->Accent == PABL_ACCENT_START) {
      Bg = Ctx->Theme.FocusStartBg;
      Border = Ctx->Theme.FocusStartBorder;
    } else if (Tile->Accent == PABL_ACCENT_DANGER) {
      Bg = Ctx->Theme.FocusDangerBg;
      Border = Ctx->Theme.FocusDangerBorder;
    } else {
      Bg = Ctx->Theme.FocusBg;
      Border = Ctx->Theme.FocusBorder;
    }
    TitleCol = Ctx->Theme.FocusText;
    SubCol = Ctx->Theme.FocusSubText;
    PillBg = Ctx->Theme.CardBg;
    PillBorder = Border;
    PillText = Tile->IsStub ? Ctx->Theme.TextMuted : Ctx->Theme.TextPrimary;
    Thick = Ctx->BorderStrong;
    AccentH = Ctx->BorderStrong * 3;
  } else {
    Bg = Ctx->Theme.CardBg;
    Border = Tile->IsStub ? Ctx->Theme.BorderSubtle : Ctx->Theme.BorderNormal;
    TitleCol = Tile->IsStub ? Ctx->Theme.TextMuted : Ctx->Theme.TextPrimary;
    SubCol = Ctx->Theme.TextSecondary;
    PillBg = Ctx->Theme.TableKeyBg;
    PillBorder = Ctx->Theme.BorderSubtle;
    PillText = Tile->IsStub ? Ctx->Theme.TextMuted : AccentCol;
    Thick = Ctx->BorderThin;
    AccentH = Ctx->BorderThin * 3;
  }

  PablCanvasDrawBox (Ctx, X, Y, W, H, Bg, Border, Thick);
  PablCanvasFillRect (Ctx, X + Thick, Y + Thick, W - (Thick * 2),
                      AccentH, AccentCol);

  Pad = (W / 14 > 10) ? (W / 14) : 10;
  IconSz = (H / 5 > 20) ? (H / 5) : 20;
  if (IconSz > (W / 3)) {
    IconSz = W / 3;
  }

  AsciiSPrint (IdxStr, sizeof (IdxStr), "%02u", IndexZeroBased + 1U);
  PablCanvasDrawText (Ctx, X + Pad, Y + Thick + AccentH + (Pad / 2),
                      IdxStr, Ctx->FontBodyPx, TRUE, SubCol);

  PablCanvasDrawTileIcon (Ctx, X + W - Pad - IconSz,
                          Y + Thick + AccentH + (Pad / 2),
                          IconSz, Tile->Icon,
                          Focused ? Ctx->Theme.FocusText : AccentCol);

  PillH = (INT32)PablCanvasLineHeight (Ctx->FontSmallPx) + 10;
  if (Tile->Badge[0] != '\0') {
    INT32 PillY = Y + H - Pad - PillH;
    INT32 PillW = W - (Pad * 2);
    if ((PillW > 20) && (PillY > (Y + IconSz + Pad))) {
      PablCanvasDrawBox (Ctx, X + Pad, PillY, PillW, PillH,
                         PillBg, PillBorder, Ctx->BorderThin);
      PablCanvasDrawTextCentered (Ctx, X + Pad, PillY, PillW, PillH,
                                  Tile->Badge, Ctx->FontSmallPx, TRUE,
                                  PillText);
    }
  }

  TitleTopY = Y + Thick + AccentH + IconSz + Pad;
  TitleMaxH = (Y + H - Pad - PillH - 6) - TitleTopY;
  if (TitleMaxH < (INT32)PablCanvasLineHeight (Ctx->FontTileTitlePx)) {
    TitleTopY = Y + ((H - (INT32)PablCanvasLineHeight (Ctx->FontTileTitlePx)) / 2);
    PablCanvasDrawTextEllipsis (Ctx, X + Pad, TitleTopY, W - (Pad * 2),
                                Tile->Title, Ctx->FontTileTitlePx, TRUE,
                                TitleCol);
  } else {
    PablCanvasDrawTextWrapped (Ctx, X + Pad, TitleTopY, W - (Pad * 2),
                               TitleMaxH, Tile->Title, Ctx->FontTileTitlePx,
                               TRUE, TitleCol, 4, FALSE);
  }
}

STATIC CONST CHAR8 *
GetBreadcrumbForPage (IN FASTBOOT_MENU_PAGE_ID PageId)
{
  switch (PageId) {
  case FASTBOOT_MENU_PAGE_REBOOT:
    return PablStr (STR_GUI_BC_REBOOT);
  case FASTBOOT_MENU_PAGE_RPMB:
    return PablStr (STR_GUI_BC_RPMB);
  case FASTBOOT_MENU_PAGE_DEVINFO:
    return PablStr (STR_GUI_BC_DEVINFO);
  case FASTBOOT_MENU_PAGE_SETTINGS:
    return PablStr (STR_GUI_BC_SETTINGS);
  case FASTBOOT_MENU_PAGE_TERMS_DECLINED:
    return PablStr (STR_GUI_BC_DECLINED);
  case FASTBOOT_MENU_PAGE_MAIN:
  default:
    return PablStr (STR_GUI_BC_MAIN);
  }
}

STATIC EFI_STATUS
RenderMetroTilePageCanvas (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    SelectedIndex
  )
{
  EFI_STATUS      Status;
  PABL_CANVAS_CTX Ctx;
  CHAR8           IdxBadge[24];
  INT32           ContentX;
  INT32           ContentW;
  INT32           CurY;
  INT32           BottomLimitY;
  INT32           DescLineH;
  INT32           DescBoxH;
  INT32           DescBoxY;
  INT32           StripTopY;
  INT32           StripAvailH;
  INT32           TileGap;
  INT32           NormalTileW;
  INT32           FocusTileW;
  INT32           NormalTileH;
  INT32           FocusTileH;
  INT32           TotalStripW;
  INT32           FocusLeftInStrip = 0;
  INT32           ScrollX = 0;
  INT32           CurTileX;
  UINT32          i;

  if ((Page == NULL) || (Page->OptionCount == 0U)) {
    return EFI_INVALID_PARAMETER;
  }
  if (SelectedIndex >= Page->OptionCount) {
    SelectedIndex = 0U;
  }

  Status = PablCanvasBeginFrame (TRUE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mLastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  AsciiSPrint (IdxBadge, sizeof (IdxBadge), "%u / %u",
               SelectedIndex + 1U, Page->OptionCount);
  CurY = PablCanvasDrawBreedHeader (&Ctx, GetBreadcrumbForPage (Page->PageId),
                                    IdxBadge, FALSE);

  if (Page->PageId == FASTBOOT_MENU_PAGE_MAIN) {
    CurY = DrawMainMenuStatusAndAlerts (&Ctx, CurY);
  }

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                 (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);

  /* Bottom description box matching sketch under the Metro tile strip */
  DescLineH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx);
  DescBoxH = (DescLineH * 2) + 18;
  if ((BottomLimitY - CurY) < (DescBoxH + 110)) {
    DescBoxH = DescLineH + 14;
  }
  DescBoxY = BottomLimitY - DescBoxH;

  PablCanvasDrawBox (&Ctx, ContentX, DescBoxY, ContentW, DescBoxH,
                     Ctx.Theme.CardBg, Ctx.Theme.BorderStrong, Ctx.BorderThin);
  PablCanvasFillRect (&Ctx, ContentX, DescBoxY, Ctx.BorderStrong * 2, DescBoxH,
                      ResolveTileAccentColor (&Ctx.Theme,
                                              Page->Tiles[SelectedIndex].Accent));
  PablCanvasDrawTextWrapped (
      &Ctx,
      ContentX + (Ctx.BorderStrong * 2) + 12,
      DescBoxY + 8,
      ContentW - (Ctx.BorderStrong * 2) - 24,
      DescBoxH - 12,
      Page->Tiles[SelectedIndex].Desc,
      Ctx.FontBodyPx,
      FALSE,
      Ctx.Theme.TextPrimary,
      2,
      FALSE);

  /* Horizontal Metro Big-Tile Strip */
  StripTopY = CurY + 4;
  StripAvailH = (DescBoxY - 10) - StripTopY;
  if (StripAvailH < 72) {
    StripAvailH = 72;
  }

  TileGap = (ContentW / 68 > 10) ? (ContentW / 68) : 10;
  if (Ctx.ScreenW >= Ctx.ScreenH) {
    /* Landscape: 5 tiles (4 normal + 1 wider focused) fill ContentW cleanly */
    NormalTileW = ((ContentW - (TileGap * 4)) * 100) / 528;
  } else {
    /* Portrait: ~2.6 large Metro tiles visible in horizontal viewport */
    NormalTileW = ((ContentW - (TileGap * 2)) * 100) / 275;
  }
  if (NormalTileW < 110) {
    NormalTileW = 110;
  }
  FocusTileW = (NormalTileW * 128) / 100;

  NormalTileH = (StripAvailH * 86) / 100;
  if (NormalTileH > ((NormalTileW * 112) / 100)) {
    NormalTileH = (NormalTileW * 112) / 100;
  }
  if (NormalTileH < 72) {
    NormalTileH = (StripAvailH > 72) ? 72 : StripAvailH;
  }
  FocusTileH = NormalTileH + ((StripAvailH - NormalTileH) / 2);
  if (FocusTileH > StripAvailH) {
    FocusTileH = StripAvailH;
  }

  TotalStripW = 0;
  for (i = 0U; i < Page->OptionCount; i++) {
    INT32 Tw = (i == SelectedIndex) ? FocusTileW : NormalTileW;
    if (i == SelectedIndex) {
      FocusLeftInStrip = TotalStripW;
    }
    TotalStripW += Tw;
    if ((i + 1U) < Page->OptionCount) {
      TotalStripW += TileGap;
    }
  }

  if (TotalStripW <= ContentW) {
    ScrollX = 0;
  } else {
    INT32 FocusCenter = FocusLeftInStrip + (FocusTileW / 2);
    ScrollX = FocusCenter - (ContentW / 2);
    if (ScrollX < 0) {
      ScrollX = 0;
    }
    if (ScrollX > (TotalStripW - ContentW)) {
      ScrollX = TotalStripW - ContentW;
    }
  }

  PablCanvasSetClip (&Ctx, ContentX, StripTopY, ContentW, StripAvailH);
  CurTileX = ContentX - ScrollX;
  for (i = 0U; i < Page->OptionCount; i++) {
    BOOLEAN IsFocus = (i == SelectedIndex);
    INT32   Tw = IsFocus ? FocusTileW : NormalTileW;
    INT32   Th = IsFocus ? FocusTileH : NormalTileH;
    INT32   Ty = StripTopY + ((StripAvailH - Th) / 2);

    if (((CurTileX + Tw) > ContentX) && (CurTileX < (ContentX + ContentW))) {
      RenderSingleMetroTile (&Ctx, &Page->Tiles[i], i, IsFocus,
                             CurTileX, Ty, Tw, Th);
    }
    CurTileX += Tw + TileGap;
  }
  PablCanvasResetClip (&Ctx);

  /* Overflow indicator tabs on left/right edges when horizontal strip pans */
  if (TotalStripW > ContentW) {
    INT32 IndW = (INT32)PablCanvasMeasureText ("<", Ctx.FontBodyPx, TRUE) + 14;
    INT32 IndH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 10;
    INT32 IndY = StripTopY + ((StripAvailH - IndH) / 2);

    if (ScrollX > 0) {
      PablCanvasDrawBox (&Ctx, ContentX, IndY, IndW, IndH,
                         Ctx.Theme.CardHdrBg, Ctx.Theme.BorderStrong,
                         Ctx.BorderThin);
      PablCanvasDrawTextCentered (&Ctx, ContentX, IndY, IndW, IndH,
                                  "<", Ctx.FontBodyPx, TRUE,
                                  Ctx.Theme.TextPrimary);
    }
    if (ScrollX < (TotalStripW - ContentW)) {
      INT32 RightX = ContentX + ContentW - IndW;
      PablCanvasDrawBox (&Ctx, RightX, IndY, IndW, IndH,
                         Ctx.Theme.CardHdrBg, Ctx.Theme.BorderStrong,
                         Ctx.BorderThin);
      PablCanvasDrawTextCentered (&Ctx, RightX, IndY, IndW, IndH,
                                  ">", Ctx.FontBodyPx, TRUE,
                                  Ctx.Theme.TextPrimary);
    }
  }

  return PablCanvasEndFrame (&Ctx);
}

STATIC VOID
DrawBreedInfoTableCard (
  IN OUT PABL_CANVAS_CTX        *Ctx,
  IN     INT32                   BoxX,
  IN     INT32                   BoxY,
  IN     INT32                   BoxW,
  IN     INT32                   BoxH,
  IN     CONST CHAR8            *SectionTitle,
  IN     CONST PABL_DEVINFO_ROW *Rows,
  IN     UINT32                  RowCount
  )
{
  INT32  Pad = 8;
  INT32  HdrH;
  INT32  TableX;
  INT32  TableY;
  INT32  TableW;
  INT32  TableAvailH;
  INT32  RowH;
  UINT32 FontPx;
  INT32  KeyColW;
  INT32  ValColW;
  UINT32 i;

  if ((Ctx == NULL) || (RowCount == 0U) || (BoxW <= 40) || (BoxH <= 40)) {
    return;
  }

  PablCanvasDrawBox (Ctx, BoxX, BoxY, BoxW, BoxH,
                     Ctx->Theme.CardBg, Ctx->Theme.BorderNormal,
                     Ctx->BorderThin);

  HdrH = (INT32)PablCanvasLineHeight (Ctx->FontBodyPx) + 10;
  PablCanvasDrawBox (Ctx, BoxX + Pad, BoxY + Pad, BoxW - (Pad * 2), HdrH,
                     Ctx->Theme.CardHdrBg, Ctx->Theme.CardHdrBorder,
                     Ctx->BorderThin);
  PablCanvasDrawTextEllipsis (Ctx, BoxX + Pad + 8, BoxY + Pad + 5,
                              BoxW - (Pad * 2) - 16, SectionTitle,
                              Ctx->FontBodyPx, TRUE, Ctx->Theme.TextPrimary);

  TableX = BoxX + Pad;
  TableY = BoxY + Pad + HdrH + 6;
  TableW = BoxW - (Pad * 2);
  TableAvailH = (BoxY + BoxH - Pad) - TableY;
  if (TableAvailH < (INT32)(RowCount * 16U)) {
    TableAvailH = (INT32)(RowCount * 16U);
  }

  RowH = TableAvailH / (INT32)RowCount;
  FontPx = Ctx->FontSmallPx;
  if (RowH >= (INT32)(PablCanvasLineHeight (Ctx->FontBodyPx) + 10U)) {
    FontPx = Ctx->FontBodyPx;
  } else if (RowH < (INT32)(PablCanvasLineHeight (FontPx) + 4U)) {
    UINT32 Fitted = (RowH > 6) ? (UINT32)(((RowH - 4) * 36) / 42) : 10U;
    if (Fitted < 10U) {
      Fitted = 10U;
    }
    FontPx = Fitted;
  }

  KeyColW = (TableW * 35) / 100;
  ValColW = TableW - KeyColW;

  for (i = 0U; i < RowCount; i++) {
    INT32 Ry = TableY + ((INT32)i * RowH);
    INT32 Rh = ((i + 1U) == RowCount)
                   ? ((TableY + TableAvailH) - Ry)
                   : (RowH + Ctx->BorderThin);
    INT32 TextOffY = (Rh - (INT32)PablCanvasLineHeight (FontPx)) / 2;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL ValCol =
        PablCanvasMapSemanticColor (&Ctx->Theme, Rows[i].LegacyColor);

    PablCanvasDrawBox (Ctx, TableX, Ry, KeyColW + Ctx->BorderThin, Rh,
                       Ctx->Theme.TableKeyBg, Ctx->Theme.BorderSubtle,
                       Ctx->BorderThin);
    PablCanvasDrawBox (Ctx, TableX + KeyColW, Ry, ValColW, Rh,
                       Ctx->Theme.CardBg, Ctx->Theme.BorderSubtle,
                       Ctx->BorderThin);

    PablCanvasDrawTextEllipsis (Ctx, TableX + 8, Ry + TextOffY,
                                KeyColW - 14, Rows[i].Key,
                                FontPx, TRUE, Ctx->Theme.TextPrimary);
    {
      INT32   LineH = (INT32)PablCanvasLineHeight (FontPx);
      BOOLEAN ValBold = (Rows[i].LegacyColor != BGR_WHITE);
      UINT32  SingleW = PablCanvasMeasureText (Rows[i].Value, FontPx, ValBold);
      if (((INT32)SingleW > (ValColW - 16)) && (Rh >= ((LineH * 2) + 6))) {
        INT32 WrapH = PablCanvasDrawTextWrapped (
            NULL, 0, 0, ValColW - 16, Rh - 4,
            Rows[i].Value, FontPx, ValBold, ValCol, 2, TRUE);
        INT32 WrapY = Ry + ((Rh - WrapH) / 2);
        if (WrapY < (Ry + 2)) {
          WrapY = Ry + 2;
        }
        PablCanvasDrawTextWrapped (
            Ctx, TableX + KeyColW + 8, WrapY, ValColW - 16, Rh - 4,
            Rows[i].Value, FontPx, ValBold, ValCol, 2, FALSE);
      } else {
        PablCanvasDrawTextEllipsis (Ctx, TableX + KeyColW + 8, Ry + TextOffY,
                                    ValColW - 16, Rows[i].Value,
                                    FontPx, ValBold, ValCol);
      }
    }
  }
}

STATIC EFI_STATUS
RenderDeviceInfoPageCanvas (
  IN BOOLEAN ForceSuperRefresh
  )
{
  EFI_STATUS       Status;
  PABL_CANVAS_CTX  Ctx;
  PABL_DEVINFO_ROW Rows[PABL_MAX_DEVINFO_ROWS];
  UINT32           RowCount = 0U;
  INT32            ContentX;
  INT32            ContentW;
  INT32            TopY;
  INT32            BottomLimitY;
  INT32            BtnH;
  INT32            BtnY;
  INT32            BoxAvailH;

  CollectFastbootDeviceInfoRows (Rows, &RowCount, ForceSuperRefresh);

  Status = PablCanvasBeginFrame (TRUE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mLastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_DEVINFO),
                                    "1 / 1", FALSE);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                 (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);

  BtnH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 18;
  BtnY = BottomLimitY - BtnH;
  BoxAvailH = (BtnY - 10) - TopY;
  if (BoxAvailH < 80) {
    BoxAvailH = 80;
  }

  if ((Ctx.ScreenW >= Ctx.ScreenH) && (RowCount > 6U)) {
    /* Landscape: dual side-by-side Breed status tables */
    UINT32 LeftCount = (RowCount + 1U) / 2U;
    UINT32 RightCount = RowCount - LeftCount;
    INT32  ColGap = 14;
    INT32  ColW = (ContentW - ColGap) / 2;

    DrawBreedInfoTableCard (&Ctx, ContentX, TopY, ColW, BoxAvailH,
                            PablStr (STR_GUI_DEVINFO_SEC_ID),
                            &Rows[0], LeftCount);
    DrawBreedInfoTableCard (&Ctx, ContentX + ColW + ColGap, TopY,
                            ContentW - ColW - ColGap, BoxAvailH,
                            PablStr (STR_GUI_DEVINFO_SEC_BOOT),
                            &Rows[LeftCount], RightCount);
  } else if (RowCount > 0U) {
    /* Portrait: single full-width Breed status table */
    DrawBreedInfoTableCard (&Ctx, ContentX, TopY, ContentW, BoxAvailH,
                            PablStr (STR_INFO_TITLE),
                            &Rows[0], RowCount);
  }

  PablCanvasDrawBreedButton (&Ctx, ContentX, BtnY, ContentW, BtnH,
                             PablStr (STR_GUI_BTN_BACK_MAIN),
                             TRUE, FALSE, FALSE);

  return PablCanvasEndFrame (&Ctx);
}

STATIC EFI_STATUS
RenderDeclinedRestorePageCanvas (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    SelectedIndex
  )
{
  EFI_STATUS      Status;
  PABL_CANVAS_CTX Ctx;
  CONST CHAR8    *TargetsCsv =
      (CONST CHAR8 *)FixedPcdGetPtr (PcdPablDeclinedRestoreTargets);
  CHAR8           IdxBadge[24];
  CHAR8           TargetsLine[MAX_MSG_SIZE];
  CHAR8           StatusLine[MAX_MSG_SIZE];
  CHAR8           BattMsg[MAX_MSG_SIZE];
  CHAR8           SlotSuffix[MAX_GPT_NAME_SIZE];
  UINT32          BattFg = BGR_WHITE;
  BOOLEAN         IsLowBatt = FALSE;
  INT32           ContentX;
  INT32           ContentW;
  INT32           TopY;
  INT32           BottomLimitY;
  INT32           BtnGap = 6;
  INT32           BtnH;
  INT32           BtnStackH;
  INT32           BtnTopY;
  INT32           CardH;
  INT32           HdrH;
  INT32           Pad = 10;
  INT32           TextY;
  UINT32          TextFontPx;
  UINT32          i;

  if ((Page == NULL) || (Page->OptionCount == 0U)) {
    return EFI_INVALID_PARAMETER;
  }
  if (SelectedIndex >= Page->OptionCount) {
    SelectedIndex = 0U;
  }
  if ((TargetsCsv == NULL) || (TargetsCsv[0] == '\0')) {
    TargetsCsv = "raw_boot,abl,xbl,partition:4";
  }

  Status = PablCanvasBeginFrame (TRUE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mLastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  AsciiSPrint (IdxBadge, sizeof (IdxBadge), "%u / %u",
               SelectedIndex + 1U, Page->OptionCount);
  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_DECLINED),
                                    IdxBadge, TRUE);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                 (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);

  BtnH = (INT32)PablCanvasLineHeight (Ctx.FontSmallPx) + 12;
  BtnStackH = ((INT32)Page->OptionCount * BtnH) +
              (((INT32)Page->OptionCount - 1) * BtnGap);
  if (BtnStackH > ((BottomLimitY - TopY) / 2)) {
    BtnH = (((BottomLimitY - TopY) / 2) -
            (((INT32)Page->OptionCount - 1) * BtnGap)) /
           (INT32)Page->OptionCount;
    if (BtnH < 22) {
      BtnH = 22;
    }
    BtnStackH = ((INT32)Page->OptionCount * BtnH) +
                (((INT32)Page->OptionCount - 1) * BtnGap);
  }

  BtnTopY = BottomLimitY - BtnStackH;
  CardH = (BtnTopY - 10) - TopY;
  if (CardH < 80) {
    CardH = 80;
  }

  /* Upper Breed red warning card */
  PablCanvasDrawBox (&Ctx, ContentX, TopY, ContentW, CardH,
                     Ctx.Theme.CardBg, Ctx.Theme.AlertDangerBorder,
                     Ctx.BorderStrong);
  HdrH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 10;
  PablCanvasDrawBox (&Ctx, ContentX + Pad, TopY + Pad, ContentW - (Pad * 2),
                     HdrH, Ctx.Theme.AlertDangerHdrBg,
                     Ctx.Theme.AlertDangerBorder, Ctx.BorderThin);
  PablCanvasDrawTextWrapped (&Ctx, ContentX + Pad + 8, TopY + Pad + 5,
                             ContentW - (Pad * 2) - 16, HdrH,
                             PablStr (STR_DECLINED_TITLE), Ctx.FontBodyPx,
                             TRUE, Ctx.Theme.AlertDangerText, 0, FALSE);

  AsciiSPrint (TargetsLine, sizeof (TargetsLine),
               PablStr (STR_DECLINED_TARGETS_FMT), TargetsCsv);
  ZeroMem (SlotSuffix, sizeof (SlotSuffix));
  UnicodeStrToAsciiStrS (GetCurrentSlotSuffix ().Suffix,
                         SlotSuffix, sizeof (SlotSuffix));
  FormatFastbootBatteryInfo (BattMsg, sizeof (BattMsg), &BattFg, &IsLowBatt);
  AsciiStrCpyS (mLastBatteryRawMsg, sizeof (mLastBatteryRawMsg), BattMsg);
  mLastBatteryFgColor = BattFg;
  mLastBatteryLowWarn = IsLowBatt;
  mLastBatteryRefreshMs = GetTimerCountms ();
  mBatteryRefreshInitialized = TRUE;

  AsciiSPrint (
      StatusLine,
      sizeof (StatusLine),
      "%a: %a  |  %a  |  %a",
      (CONST CHAR8 *)FixedPcdGetPtr (PcdABLProduct),
      (SlotSuffix[0] != '\0') ? SlotSuffix : PablStr (STR_INFO_NON_AB),
      IsUnlocked () ? PablStr (STR_INFO_UNLOCKED) : PablStr (STR_INFO_LOCKED),
      BattMsg);

  TextFontPx = Ctx.FontSmallPx;
  TextY = TopY + Pad + HdrH + 8;
  TextY += PablCanvasDrawTextWrapped (
               &Ctx, ContentX + Pad, TextY, ContentW - (Pad * 2),
               (TopY + CardH - Pad) - TextY, TargetsLine,
               TextFontPx, TRUE, Ctx.Theme.TextPrimary, 2, FALSE) + 6;
  if (TextY < (TopY + CardH - Pad - 20)) {
    TextY += PablCanvasDrawTextWrapped (
                 &Ctx, ContentX + Pad, TextY, ContentW - (Pad * 2),
                 (TopY + CardH - Pad) - TextY,
                 PablStr (STR_DECLINED_ORDER_WARN),
                 TextFontPx, FALSE, Ctx.Theme.SemanticErr, 2, FALSE) + 6;
  }
  if (TextY < (TopY + CardH - Pad - 20)) {
    TextY += PablCanvasDrawTextWrapped (
                 &Ctx, ContentX + Pad, TextY, ContentW - (Pad * 2),
                 (TopY + CardH - Pad) - TextY,
                 PablStr (STR_DECLINED_VOLATILE_NOTE),
                 TextFontPx, FALSE, Ctx.Theme.TextSecondary, 2, FALSE) + 4;
  }
  if (TextY < (TopY + CardH - Pad - 14)) {
    PablCanvasDrawTextEllipsis (
        &Ctx, ContentX + Pad, TextY, ContentW - (Pad * 2),
        StatusLine, TextFontPx, IsLowBatt,
        IsLowBatt ? Ctx.Theme.SemanticErr : Ctx.Theme.SemanticInfo);
  }

  /* Lower vertical rectangular button list */
  for (i = 0U; i < Page->OptionCount; i++) {
    INT32 By = BtnTopY + ((INT32)i * (BtnH + BtnGap));
    BOOLEAN IsDanger = (Page->Tiles[i].Accent == PABL_ACCENT_DANGER);
    PablCanvasDrawBreedButton (&Ctx, ContentX, By, ContentW, BtnH,
                               Page->Tiles[i].Title,
                               (i == SelectedIndex),
                               IsDanger, FALSE);
  }

  return PablCanvasEndFrame (&Ctx);
}

STATIC EFI_STATUS
RenderActiveFastbootPage (
  IN UINT32  SelectedIndex,
  IN BOOLEAN ForceSuperRefresh
  )
{
  CONST FASTBOOT_MENU_PAGE *Page;

  if (mActiveFastbootPage >= FASTBOOT_MENU_PAGE_MAX) {
    return EFI_INVALID_PARAMETER;
  }

  Page = &mFastbootMenuPages[mActiveFastbootPage];
  if (mActiveFastbootPage == FASTBOOT_MENU_PAGE_DEVINFO) {
    return RenderDeviceInfoPageCanvas (ForceSuperRefresh);
  }
  if (mActiveFastbootPage == FASTBOOT_MENU_PAGE_TERMS_DECLINED) {
    return RenderDeclinedRestorePageCanvas (Page, SelectedIndex);
  }
  return RenderMetroTilePageCanvas (Page, SelectedIndex);
}

EFI_STATUS
UpdateFastbootOptionItem (
  IN  UINT32  OptionItem,
  OUT UINT32 *pLocation OPTIONAL
  )
{
  if (pLocation != NULL) {
    *pLocation = 0U;
  }
  return RenderActiveFastbootPage (OptionItem, FALSE);
}

STATIC EFI_STATUS
ApplyFastbootMenuPage (
  IN  OPTION_MENU_INFO     *OptionMenuInfo,
  IN  FASTBOOT_MENU_PAGE_ID PageId,
  IN  UINT32                InitialIndex,
  OUT UINT32               *pLocation OPTIONAL
  )
{
  FASTBOOT_MENU_PAGE *Page;
  UINT32              i;
  UINT32              SelectedIndex;

  if ((OptionMenuInfo == NULL) || (PageId >= FASTBOOT_MENU_PAGE_MAX)) {
    return EFI_INVALID_PARAMETER;
  }

  Page = &mFastbootMenuPages[PageId];
  if ((Page->Options == NULL) || (Page->OptionCount == 0U) ||
      (Page->OptionCount > OPTION_ACTION_MAX)) {
    return EFI_INVALID_PARAMETER;
  }

  mActiveFastbootPage = PageId;
  SelectedIndex = (InitialIndex < Page->OptionCount) ? InitialIndex : 0U;

  OptionMenuInfo->Info.MsgInfo = Page->Options;
  OptionMenuInfo->Info.OptionNum = Page->OptionCount;
  OptionMenuInfo->Info.OptionIndex = SelectedIndex;
  OptionMenuInfo->Info.MenuType = DISPLAY_MENU_FASTBOOT;
  for (i = 0U; i < Page->OptionCount; i++) {
    OptionMenuInfo->Info.OptionItems[i] = i;
  }

  return UpdateFastbootOptionItem (SelectedIndex, pLocation);
}

EFI_STATUS
EnterFastbootSubmenu (
  IN OPTION_MENU_INFO     *OptionMenuInfo,
  IN FASTBOOT_MENU_PAGE_ID PageId
  )
{
  if ((OptionMenuInfo == NULL) || (PageId >= FASTBOOT_MENU_PAGE_MAX) ||
      (mActiveFastbootPage >= FASTBOOT_MENU_PAGE_MAX)) {
    return EFI_INVALID_PARAMETER;
  }

  if ((PageId == FASTBOOT_MENU_PAGE_RPMB) &&
      !FixedPcdGetBool (PcdPablNoAvbSupported)) {
    return EFI_UNSUPPORTED;
  }

  mFastbootMenuPages[mActiveFastbootPage].SavedIndex =
      OptionMenuInfo->Info.OptionIndex;
  if (PageId == FASTBOOT_MENU_PAGE_RPMB) {
    InitFastbootRpmbPage ();
  } else if (PageId == FASTBOOT_MENU_PAGE_SETTINGS) {
    InitFastbootSettingsPage ();
  } else if (PageId == FASTBOOT_MENU_PAGE_DEVINFO) {
    InitFastbootDevInfoPage ();
  }
  return ApplyFastbootMenuPage (OptionMenuInfo, PageId, 0U, NULL);
}

EFI_STATUS
RefreshFastbootRpmbSubmenu (
  IN OPTION_MENU_INFO *OptionMenuInfo
  )
{
  InitFastbootRpmbPage ();
  if ((OptionMenuInfo != NULL) &&
      (mActiveFastbootPage == FASTBOOT_MENU_PAGE_RPMB)) {
    return ApplyFastbootMenuPage (OptionMenuInfo,
                                  FASTBOOT_MENU_PAGE_RPMB,
                                  OptionMenuInfo->Info.OptionIndex,
                                  NULL);
  }
  return EFI_SUCCESS;
}

EFI_STATUS
ExitFastbootSubmenu (
  IN OPTION_MENU_INFO *OptionMenuInfo
  )
{
  FASTBOOT_MENU_PAGE_ID ParentId;
  UINT32                SavedIndex;

  if ((OptionMenuInfo == NULL) ||
      (mActiveFastbootPage >= FASTBOOT_MENU_PAGE_MAX)) {
    return EFI_INVALID_PARAMETER;
  }

  ParentId = mFastbootMenuPages[mActiveFastbootPage].ParentPageId;
  if (ParentId >= FASTBOOT_MENU_PAGE_MAX) {
    ParentId = FASTBOOT_MENU_PAGE_MAIN;
  }
  if (ParentId == FASTBOOT_MENU_PAGE_MAIN) {
    InitFastbootMainPage ();
  }
  SavedIndex = mFastbootMenuPages[ParentId].SavedIndex;
  return ApplyFastbootMenuPage (OptionMenuInfo, ParentId, SavedIndex, NULL);
}

STATIC EFI_STATUS
FastbootMenuShowScreen (
  IN OUT OPTION_MENU_INFO     *OptionMenuInfo,
  IN     FASTBOOT_MENU_PAGE_ID InitialPage,
  IN     UINT32                InitialIndex,
  IN     BOOLEAN               ResetSavedIndices
  )
{
  EFI_STATUS Status;
  UINT32     Location = 0U;
  UINT32     i;

  ZeroMem (&OptionMenuInfo->Info, sizeof (MENU_OPTION_ITEM_INFO));
  RebuildAllFastbootPages ();

  if (IsLicenseTermsDeclined ()) {
    InitialPage = FASTBOOT_MENU_PAGE_TERMS_DECLINED;
  } else if ((InitialPage >= FASTBOOT_MENU_PAGE_MAX) ||
             (InitialPage == FASTBOOT_MENU_PAGE_TERMS_DECLINED)) {
    InitialPage = FASTBOOT_MENU_PAGE_MAIN;
  }

  if (ResetSavedIndices) {
    for (i = 0U; i < FASTBOOT_MENU_PAGE_MAX; i++) {
      mFastbootMenuPages[i].SavedIndex = 0U;
    }
  }

  Status = ApplyFastbootMenuPage (OptionMenuInfo, InitialPage,
                                  InitialIndex, &Location);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mFastbootMenuVisible = TRUE;
  return EFI_SUCCESS;
}

VOID
RefreshFastbootDeviceInfo (VOID)
{
  UINT64          NowMs;
  UINT32          FgColor = BGR_WHITE;
  BOOLEAN         IsLowBatt = FALSE;
  CHAR8           RawMsg[MAX_MSG_SIZE] = "";
  CHAR8           LateMsg[MAX_MSG_SIZE] = "";
  BOOLEAN         ShowLateNow;
  UINT32          RtcHour = 0U;
  UINT32          RtcMin = 0U;
  PABL_THEME_MODE CurTheme;
  BOOLEAN         NeedRedraw = FALSE;

  if (!IsEnableDisplayMenuFlagSupported () ||
      !mFastbootMenuVisible ||
      (gMenuInfo.Info.MenuType != DISPLAY_MENU_FASTBOOT)) {
    return;
  }

  NowMs = GetTimerCountms ();
  if (mBatteryRefreshInitialized &&
      (NowMs >= mLastBatteryRefreshMs) &&
      ((NowMs - mLastBatteryRefreshMs) < FASTBOOT_BATTERY_REFRESH_INTERVAL_MS)) {
    return;
  }
  mLastBatteryRefreshMs = NowMs;

  FormatFastbootBatteryInfo (RawMsg, sizeof (RawMsg), &FgColor, &IsLowBatt);
  if ((AsciiStrCmp (RawMsg, mLastBatteryRawMsg) != 0) ||
      (FgColor != mLastBatteryFgColor) ||
      (IsLowBatt != mLastBatteryLowWarn)) {
    NeedRedraw = TRUE;
  }

  ShowLateNow = FormatFastbootLateNightTip (LateMsg, sizeof (LateMsg));
  if ((ShowLateNow != mLastLateNightShown) ||
      (ShowLateNow && (AsciiStrCmp (LateMsg, mLastLateNightRawMsg) != 0))) {
    NeedRedraw = TRUE;
  }

  CurTheme = (PablQueryRtcLocalTime (&RtcHour, &RtcMin) &&
              (RtcHour >= 7U) && (RtcHour < 18U))
                 ? PABL_THEME_LIGHT
                 : PABL_THEME_DARK;
  if (CurTheme != mLastRenderedThemeMode) {
    NeedRedraw = TRUE;
  }

  if (NeedRedraw) {
    if (mActiveFastbootPage == FASTBOOT_MENU_PAGE_SETTINGS) {
      InitFastbootSettingsPage ();
    }
    RenderActiveFastbootPage (gMenuInfo.Info.OptionIndex, FALSE);
  }
}

VOID
RefreshFastbootTrailingBootInfo (VOID)
{
  if (!IsEnableDisplayMenuFlagSupported () ||
      !mFastbootMenuVisible ||
      (gMenuInfo.Info.MenuType != DISPLAY_MENU_FASTBOOT)) {
    return;
  }

  RebuildAllFastbootPages ();
  RenderActiveFastbootPage (gMenuInfo.Info.OptionIndex, FALSE);
}

VOID
RefreshFastbootRegionInfo (VOID)
{
  if (!IsEnableDisplayMenuFlagSupported () ||
      !mFastbootMenuVisible ||
      (gMenuInfo.Info.MenuType != DISPLAY_MENU_FASTBOOT)) {
    return;
  }

  if (mActiveFastbootPage == FASTBOOT_MENU_PAGE_DEVINFO) {
    RenderActiveFastbootPage (gMenuInfo.Info.OptionIndex, FALSE);
  }
}

VOID
RefreshFastbootSuperInfo (VOID)
{
  if (!IsEnableDisplayMenuFlagSupported () ||
      !mFastbootMenuVisible ||
      (gMenuInfo.Info.MenuType != DISPLAY_MENU_FASTBOOT)) {
    return;
  }

  if (mActiveFastbootPage == FASTBOOT_MENU_PAGE_DEVINFO) {
    RenderActiveFastbootPage (gMenuInfo.Info.OptionIndex, TRUE);
  }
}

VOID
SuspendFastbootMenuDisplay (VOID)
{
  mFastbootMenuVisible = FALSE;
  if (mActiveFastbootPage < FASTBOOT_MENU_PAGE_MAX) {
    mReturnFastbootPage = mActiveFastbootPage;
    mFastbootMenuPages[mActiveFastbootPage].SavedIndex =
        gMenuInfo.Info.OptionIndex;
  }
}

STATIC VOID
DisplayFastbootMenuInternal (
  IN FASTBOOT_MENU_PAGE_ID InitialPage,
  IN UINT32                InitialIndex,
  IN BOOLEAN               ResetSavedIndices,
  IN BOOLEAN               ResetConsolePane
  )
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    return;
  }

  OptionMenuInfo = &gMenuInfo;
  DrawMenuInit ();
  if (ResetConsolePane) {
    DEBUG ((EFI_D_WARN, "\v[Fastboot] Log output confined to bottom 1/3\n"));
  }
  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;

  Status = FastbootMenuShowScreen (OptionMenuInfo,
                                   InitialPage,
                                   InitialIndex,
                                   ResetSavedIndices);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to show fastboot menu on screen: %r\n",
            Status));
    return;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  DEBUG ((EFI_D_VERBOSE, "Creating fastboot menu keys detect event\n"));
}

VOID
DisplayFastbootMenu (VOID)
{
  FASTBOOT_MENU_PAGE_ID Page = IsLicenseTermsDeclined ()
                                   ? FASTBOOT_MENU_PAGE_TERMS_DECLINED
                                   : FASTBOOT_MENU_PAGE_MAIN;
  mReturnFastbootPage = Page;
  DisplayFastbootMenuInternal (Page, 0U, TRUE, TRUE);
}

VOID
ResumeFastbootMenu (VOID)
{
  FASTBOOT_MENU_PAGE_ID Page = FASTBOOT_MENU_PAGE_MAIN;
  UINT32                Idx = 0U;

  if (IsLicenseTermsDeclined ()) {
    Page = FASTBOOT_MENU_PAGE_TERMS_DECLINED;
    Idx = mFastbootMenuPages[Page].SavedIndex;
  } else if ((mReturnFastbootPage < FASTBOOT_MENU_PAGE_MAX) &&
             (mReturnFastbootPage != FASTBOOT_MENU_PAGE_TERMS_DECLINED)) {
    Page = mReturnFastbootPage;
    Idx = mFastbootMenuPages[Page].SavedIndex;
  }
  DisplayFastbootMenuInternal (Page, Idx, FALSE, FALSE);
}

VOID
RefreshFastbootMenuLanguage (VOID)
{
  FASTBOOT_MENU_PAGE_ID Page = FASTBOOT_MENU_PAGE_MAIN;
  UINT32                Idx = 0U;

  if (!IsEnableDisplayMenuFlagSupported () ||
      !mFastbootMenuVisible ||
      (gMenuInfo.Info.MenuType != DISPLAY_MENU_FASTBOOT)) {
    return;
  }

  if (IsLicenseTermsDeclined ()) {
    Page = FASTBOOT_MENU_PAGE_TERMS_DECLINED;
  } else if ((mActiveFastbootPage < FASTBOOT_MENU_PAGE_MAX) &&
             (mActiveFastbootPage != FASTBOOT_MENU_PAGE_TERMS_DECLINED)) {
    Page = mActiveFastbootPage;
  }
  Idx = gMenuInfo.Info.OptionIndex;

  RebuildAllFastbootPages ();
  ApplyFastbootMenuPage (&gMenuInfo, Page, Idx, NULL);
  mFastbootMenuVisible = TRUE;
}
