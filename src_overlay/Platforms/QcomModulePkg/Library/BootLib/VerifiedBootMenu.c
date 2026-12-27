/* Copyright (c) 2016-2021, The Linux Foundation. All rights reserved.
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
 * Copyright (c) 2022 Qualcomm Innovation Center, Inc. All rights reserved.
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

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/BootLinux.h>
#include <Library/Debug.h>
#include <Library/DebugLib.h>
#include <Library/DeviceInfo.h>
#include <Library/DrawUI.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/MenuKeysDetection.h>
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UnlockMenu.h>
#include <Library/UpdateDeviceTree.h>
#include <Library/VerifiedBoot.h>
#include <Library/VerifiedBootMenu.h>
#include <Protocol/EFIVerifiedBoot.h>
#include <Uefi.h>

#define FINGERPRINT_LINE_LEN          16
#define FINGERPRINT_FORMATED_LINE_LEN (FINGERPRINT_LINE_LEN + 5)
#define VERIFIED_BOOT_OPTION_NUM      5U

STATIC OPTION_MENU_INFO gMenuInfo;
STATIC MENU_MSG_INFO    mVbNoticeItem;
STATIC MENU_MSG_INFO    mVbOptionItems[VERIFIED_BOOT_OPTION_NUM];
STATIC DISPLAY_MENU_TYPE mActiveVbWarnType = DISPLAY_MENU_YELLOW;
STATIC CHAR8            mVbFingerprintText[MAX_MSG_SIZE];

STATIC VOID
GetHexString (CHAR8 *Target, UINT8 *Source, UINTN Len)
{
  UINTN TargetIndex;
  UINTN SourceIndex = 0U;
  UINTN TargetLen = Len * 2U;
  CHAR8 HexBuf[3];

  for (TargetIndex = 0U; TargetIndex < TargetLen; TargetIndex += 2U) {
    AsciiSPrint (HexBuf, sizeof (HexBuf), "%02x", Source[SourceIndex]);
    gBS->CopyMem (Target + TargetIndex, HexBuf, 2U);
    SourceIndex++;
  }
}

STATIC VOID
GetDisplayOutPut (
  CHAR8 *Target,
  UINTN  TargetLen,
  CHAR8 *Source,
  UINTN  SourceLen
  )
{
  UINTN       LastLineCharsCount;
  UINTN       TargetIndex = 0U;
  UINTN       SourceIndex = 0U;
  UINTN       LineNum;
  UINTN       FinalLen;
  CONST CHAR8 Id[] = "ID: ";
  CONST CHAR8 StartlineSpace[] = "    ";
  UINTN       NumberOfLines = (SourceLen / FINGERPRINT_LINE_LEN) +
                              (((SourceLen % FINGERPRINT_LINE_LEN) == 0U) ? 0U : 1U);

  FinalLen = (AsciiStrLen (Id) + 1U) * NumberOfLines + SourceLen;
  while (FinalLen > (TargetLen - 1U)) {
    NumberOfLines--;
    FinalLen -= FINGERPRINT_FORMATED_LINE_LEN;
    SourceLen -= FINGERPRINT_LINE_LEN;
  }

  for (LineNum = 0U; LineNum < NumberOfLines; LineNum++) {
    if (LineNum == 0U) {
      gBS->CopyMem (Target + TargetIndex, (VOID *)Id, AsciiStrLen (Id));
    } else {
      gBS->CopyMem (Target + TargetIndex, (VOID *)StartlineSpace,
                    AsciiStrLen (StartlineSpace));
    }
    TargetIndex += AsciiStrLen (Id);
    if ((SourceLen - SourceIndex) >= FINGERPRINT_LINE_LEN) {
      gBS->CopyMem (Target + TargetIndex, Source + SourceIndex,
                    FINGERPRINT_LINE_LEN);
      TargetIndex += FINGERPRINT_LINE_LEN;
      SourceIndex += FINGERPRINT_LINE_LEN;
    } else {
      LastLineCharsCount = SourceLen % FINGERPRINT_LINE_LEN;
      gBS->CopyMem (Target + TargetIndex, Source + SourceIndex,
                    LastLineCharsCount);
      TargetIndex += LastLineCharsCount;
      SourceIndex += LastLineCharsCount;
    }
    Target[TargetIndex++] = '\n';
  }
  Target[TargetIndex] = '\0';
}

STATIC EFI_STATUS
RenderVbOptionMenuCanvas (
  IN CONST OPTION_MENU_INFO *OptionMenuInfo
  )
{
  EFI_STATUS      Status;
  PABL_CANVAS_CTX Ctx;
  INT32           ContentX;
  INT32           ContentW;
  INT32           TopY;
  INT32           BottomLimitY;
  INT32           BtnGap = 8;
  INT32           BtnH;
  INT32           StackH;
  INT32           BtnTopY;
  UINT32          SelectedIdx;
  UINT32          i;

  if (OptionMenuInfo == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  SelectedIdx = OptionMenuInfo->Info.OptionIndex;
  Status = PablCanvasBeginFrame (TRUE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  PablCanvasFillPageBackground (&Ctx);
  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_VBWARN),
                                    NULL, FALSE);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                 (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);

  PablCanvasDrawTextWrapped (&Ctx, ContentX, TopY, ContentW, 80,
                             PablStr (STR_VB_OPT_HINT), Ctx.FontBodyPx,
                             FALSE, Ctx.Theme.TextSecondary, 2, FALSE);

  BtnH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 16;
  StackH = ((INT32)VERIFIED_BOOT_OPTION_NUM * BtnH) +
           (((INT32)VERIFIED_BOOT_OPTION_NUM - 1) * BtnGap);
  BtnTopY = BottomLimitY - StackH;

  for (i = 0U; i < VERIFIED_BOOT_OPTION_NUM; i++) {
    INT32 By = BtnTopY + ((INT32)i * (BtnH + BtnGap));
    PablCanvasDrawBreedButton (&Ctx, ContentX, By, ContentW, BtnH,
                               mVbOptionItems[i].Msg,
                               (i == SelectedIdx),
                               FALSE, FALSE);
  }

  return PablCanvasEndFrame (&Ctx);
}

EFI_STATUS
RefreshVerifiedBootOptionSelection (
  IN OPTION_MENU_INFO *OptionMenuInfo
  )
{
  return RenderVbOptionMenuCanvas (OptionMenuInfo);
}

EFI_STATUS
VerifiedBootOptionMenuShowScreen (OPTION_MENU_INFO *OptionMenuInfo)
{
  STATIC CONST PABL_STR_ID OptStrs[VERIFIED_BOOT_OPTION_NUM] = {
    STR_VB_OPT_POWEROFF,
    STR_VB_OPT_RESTART,
    STR_VB_OPT_RECOVERY,
    STR_VB_OPT_FASTBOOT,
    STR_VB_OPT_BACK
  };
  STATIC CONST UINT32 OptActions[VERIFIED_BOOT_OPTION_NUM] = {
    POWEROFF,
    RESTART,
    RECOVER,
    FASTBOOT,
    BACK
  };
  UINT32 i;

  if (!Is_VERIFIED_BOOT_2 ()) {
    return EFI_UNSUPPORTED;
  }

  ZeroMem (mVbOptionItems, sizeof (mVbOptionItems));
  ZeroMem (&OptionMenuInfo->Info, sizeof (MENU_OPTION_ITEM_INFO));

  for (i = 0U; i < VERIFIED_BOOT_OPTION_NUM; i++) {
    AsciiStrnCpyS (mVbOptionItems[i].Msg, sizeof (mVbOptionItems[i].Msg),
                   PablStr (OptStrs[i]), sizeof (mVbOptionItems[i].Msg) - 1U);
    mVbOptionItems[i].Attribute = OPTION_ITEM;
    mVbOptionItems[i].Action = OptActions[i];
    OptionMenuInfo->Info.OptionItems[i] = i;
  }

  OptionMenuInfo->Info.MsgInfo = mVbOptionItems;
  OptionMenuInfo->Info.MenuType = DISPLAY_MENU_MORE_OPTION;
  OptionMenuInfo->Info.OptionNum = VERIFIED_BOOT_OPTION_NUM;
  OptionMenuInfo->Info.OptionIndex = 0U;

  return RenderVbOptionMenuCanvas (OptionMenuInfo);
}

STATIC EFI_STATUS
RenderVbWarnScreenCanvas (
  IN DISPLAY_MENU_TYPE Type,
  IN CONST CHAR8      *NoticeText
  )
{
  EFI_STATUS                    Status;
  PABL_CANVAS_CTX               Ctx;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Accent;
  CONST CHAR8                  *BodyText = "";
  INT32                         ContentX;
  INT32                         ContentW;
  INT32                         TopY;
  INT32                         BottomLimitY;
  INT32                         CardH;
  INT32                         Pad = 14;
  INT32                         CurY;

  switch (Type) {
  case DISPLAY_MENU_YELLOW:
    BodyText = PablStr (STR_VB_YELLOW_MSG);
    break;
  case DISPLAY_MENU_ORANGE:
    BodyText = PablStr (STR_VB_ORANGE_MSG);
    break;
  case DISPLAY_MENU_RED:
    BodyText = PablStr (STR_VB_RED_MSG);
    break;
  case DISPLAY_MENU_EIO:
  default:
    BodyText = PablStr (STR_VB_EIO_MSG);
    break;
  }

  Status = PablCanvasBeginFrame (TRUE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Accent = ((Type == DISPLAY_MENU_RED) || (Type == DISPLAY_MENU_EIO))
               ? Ctx.Theme.SemanticErr
               : Ctx.Theme.SemanticWarn;

  PablCanvasFillPageBackground (&Ctx);
  TopY = PablCanvasDrawBreedHeader (
      &Ctx, PablStr (STR_GUI_BC_VBWARN), NULL,
      ((Type == DISPLAY_MENU_RED) || (Type == DISPLAY_MENU_EIO)));

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                 (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);
  CardH = BottomLimitY - TopY;
  if (CardH < 100) {
    CardH = 100;
  }

  PablCanvasDrawBox (&Ctx, ContentX, TopY, ContentW, CardH,
                     Ctx.Theme.CardBg, Accent, Ctx.BorderStrong);

  CurY = TopY + Pad;
  CurY += PablCanvasDrawTextWrapped (
              &Ctx, ContentX + Pad, CurY, ContentW - (Pad * 2),
              CardH / 2, BodyText, Ctx.FontBodyPx, FALSE,
              Ctx.Theme.TextPrimary, 4, FALSE) + 10;

  PablCanvasDrawText (&Ctx, ContentX + Pad, CurY, "g.co/ABH",
                      Ctx.FontBodyPx, TRUE, Accent);
  CurY += (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 12;

  if ((Type == DISPLAY_MENU_YELLOW) && (mVbFingerprintText[0] != '\0')) {
    CurY += PablCanvasDrawTextWrapped (
                &Ctx, ContentX + Pad, CurY, ContentW - (Pad * 2),
                (TopY + CardH - Pad) - CurY, mVbFingerprintText,
                Ctx.FontSmallPx, FALSE, Ctx.Theme.TextSecondary, 2, FALSE) + 10;
  }

  if ((NoticeText != NULL) && (NoticeText[0] != '\0')) {
    INT32 BtnH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 16;
    INT32 BtnY = TopY + CardH - Pad - BtnH;
    if (BtnY > CurY) {
      PablCanvasDrawBreedButton (&Ctx, ContentX + Pad, BtnY,
                                 ContentW - (Pad * 2), BtnH,
                                 NoticeText, TRUE, FALSE, FALSE);
    }
  }

  return PablCanvasEndFrame (&Ctx);
}

EFI_STATUS
VerifiedBootMenuUpdateShowScreen (OPTION_MENU_INFO *OptionMenuInfo)
{
  if (!Is_VERIFIED_BOOT_2 ()) {
    return EFI_UNSUPPORTED;
  }

  OptionMenuInfo->Info.TimeoutTime = 60U;
  OptionMenuInfo->Info.MsgInfo->Action = POWEROFF;
  return RenderVbWarnScreenCanvas (mActiveVbWarnType,
                                   PablStr (STR_VB_CONTINUE_BOOT_SHORT));
}

EFI_STATUS
VerifiedBootMenuShowScreen (
  OPTION_MENU_INFO *OptionMenuInfo,
  DISPLAY_MENU_TYPE Type
  )
{
  EFI_STATUS   Status;
  CONST CHAR8 *Notice = "";

  if (!Is_VERIFIED_BOOT_2 ()) {
    return EFI_UNSUPPORTED;
  }
  if (Type > DISPLAY_MENU_EIO) {
    return EFI_INVALID_PARAMETER;
  }

  mActiveVbWarnType = Type;
  mVbFingerprintText[0] = '\0';

  if ((Type == DISPLAY_MENU_YELLOW) || (Type == DISPLAY_MENU_ORANGE)) {
    Notice = PablStr (STR_VB_PAUSE_BOOT);
  } else if (Type == DISPLAY_MENU_EIO) {
    Notice = PablStr (STR_VB_CONTINUE_BOOT_SHORT);
  }

  if (Type == DISPLAY_MENU_YELLOW) {
    UINT8 FingerPrint[MAX_MSG_SIZE];
    UINTN FingerPrintLen = 0U;

    Status = GetCertFingerPrint (FingerPrint, ARRAY_SIZE (FingerPrint),
                                 &FingerPrintLen);
    if (Status == EFI_SUCCESS) {
      UINTN  DisplayStrLen = FingerPrintLen * 2U;
      CHAR8 *DisplayStr = AllocateZeroPool (DisplayStrLen);
      if (DisplayStr == NULL) {
        return EFI_OUT_OF_RESOURCES;
      }
      GetHexString (DisplayStr, FingerPrint, FingerPrintLen);
      GetDisplayOutPut (mVbFingerprintText, sizeof (mVbFingerprintText),
                        DisplayStr, DisplayStrLen);
      FreePool (DisplayStr);
    } else {
      AsciiSPrint (mVbFingerprintText, sizeof (mVbFingerprintText),
                   PablStr (STR_VB_ID_UNSUPPORTED_FMT), "unsupported");
    }
  }

  ZeroMem (&OptionMenuInfo->Info, sizeof (MENU_OPTION_ITEM_INFO));
  ZeroMem (&mVbNoticeItem, sizeof (mVbNoticeItem));
  AsciiStrnCpyS (mVbNoticeItem.Msg, sizeof (mVbNoticeItem.Msg),
                 Notice, sizeof (mVbNoticeItem.Msg) - 1U);
  OptionMenuInfo->Info.MsgInfo = &mVbNoticeItem;
  OptionMenuInfo->Info.MenuType = Type;
  OptionMenuInfo->Info.TimeoutTime =
      ((Type == DISPLAY_MENU_RED) || (Type == DISPLAY_MENU_EIO)) ? 30U : 10U;

  return RenderVbWarnScreenCanvas (Type, Notice);
}

EFI_STATUS
DisplayVerifiedBootMenu (DISPLAY_MENU_TYPE Type)
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;

  if (!Is_VERIFIED_BOOT_2 ()) {
    return EFI_UNSUPPORTED;
  }
  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }

  OptionMenuInfo = &gMenuInfo;
  DrawMenuInit ();
  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;

  Status = VerifiedBootMenuShowScreen (OptionMenuInfo, Type);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to show verified menu on screen: %r\n",
            Status));
    return Status;
  }
  if (Type != DISPLAY_MENU_RED) {
    MenuKeysDetectionInit (OptionMenuInfo);
  }
  return Status;
}
