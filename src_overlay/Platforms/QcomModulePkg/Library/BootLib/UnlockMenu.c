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
 * Copyright (c) 2022, 2025 Qualcomm Innovation Center, Inc. All rights reserved.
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
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UnlockMenu.h>
#include <Library/UpdateDeviceTree.h>
#include <Uefi.h>

#define CONFIRM_MAX_PARAGRAPHS 8U
#define CONFIRM_OPTION_NUM     2U
#define LICENSE_OPTION_NUM     3U
#define LICENSE_ACCEPT_OPT_IDX 1U
#define LICENSE_LANG_OPT_IDX   2U

STATIC OPTION_MENU_INFO gMenuInfo;

STATIC UNLOCK_INFO mUnlockInfo[] = {
  [DISPLAY_MENU_LOCK]            = {UNLOCK, FALSE},
  [DISPLAY_MENU_UNLOCK]          = {UNLOCK, TRUE},
  [DISPLAY_MENU_LOCK_CRITICAL]   = {UNLOCK_CRITICAL, FALSE},
  [DISPLAY_MENU_UNLOCK_CRITICAL] = {UNLOCK_CRITICAL, TRUE},
};

typedef enum {
  PABL_MODAL_PARA_NORMAL = 0,
  PABL_MODAL_PARA_WARN,
  PABL_MODAL_PARA_DANGER,
  PABL_MODAL_PARA_MUTED
} PABL_MODAL_PARA_STYLE;

typedef struct {
  CHAR8                 Title[128];
  CHAR8                 Paragraphs[CONFIRM_MAX_PARAGRAPHS][MAX_MSG_SIZE];
  PABL_MODAL_PARA_STYLE ParaStyle[CONFIRM_MAX_PARAGRAPHS];
  UINT32                ParaCount;
  MENU_MSG_INFO         Options[3];
} PABL_MODAL_STATE;

STATIC PABL_MODAL_STATE mModalState;
STATIC BOOLEAN          mPendingVbModeTargetEnable = FALSE;

STATIC UINT64  mLicenseTermsStartMs = 0ULL;
STATIC UINT32  mLicenseTermsLastRemSec = 0xFFFFFFFFU;
STATIC BOOLEAN mLicenseTermsFromFastboot = FALSE;
STATIC BOOLEAN mLicenseTermsReviewMode = FALSE;
STATIC BOOLEAN mLicenseTermsPersistFailed = FALSE;
STATIC UINT8   mLicenseTermsLang = PABL_UI_LANG_ZH;

VOID
ResetDeviceUnlockStatus (INTN Type)
{
  EFI_STATUS  Result;
  DeviceInfo *DevInfo = NULL;

  if ((Type != DISPLAY_MENU_UNLOCK) &&
      (Type != DISPLAY_MENU_UNLOCK_CRITICAL) &&
      (Type != DISPLAY_MENU_LOCK) &&
      (Type != DISPLAY_MENU_LOCK_CRITICAL)) {
    DEBUG ((EFI_D_ERROR, "Invalid unlock menu type: %d\n", Type));
    return;
  }

  DevInfo = AllocateZeroPool (sizeof (DeviceInfo));
  if (DevInfo == NULL) {
    DEBUG ((EFI_D_ERROR, "Failed to allocate zero pool for device info.\n"));
    goto Exit;
  }

  Result = ReadWriteDeviceInfo (READ_CONFIG, DevInfo, sizeof (DeviceInfo));
  if (Result != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to Read Device Info: %r\n", Result));
    goto Exit;
  }

  Result = SetDeviceUnlockValue (mUnlockInfo[Type].UnlockType,
                                 mUnlockInfo[Type].UnlockValue);
  if (Result != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Failed to update the unlock status: %r\n", Result));
  }

Exit:
  if (DevInfo != NULL) {
    FreePool (DevInfo);
  }
}

STATIC UINT32
ComputeLicenseTermsRemainingSec (VOID)
{
  UINT64 NowMs = GetTimerCountms ();
  UINT64 ElapsedMs;

  if (NowMs <= mLicenseTermsStartMs) {
    ElapsedMs = 0ULL;
  } else {
    ElapsedMs = NowMs - mLicenseTermsStartMs;
  }

  if (ElapsedMs >= PABL_LICENSE_TERMS_DELAY_MS) {
    return 0U;
  }
  return (UINT32)DivU64x32 ((PABL_LICENSE_TERMS_DELAY_MS - ElapsedMs) + 999ULL,
                            1000U);
}

BOOLEAN
IsLicenseTermsDelayElapsed (VOID)
{
  return (ComputeLicenseTermsRemainingSec () == 0U);
}

BOOLEAN
IsLicenseTermsLaunchedFromFastboot (VOID)
{
  return mLicenseTermsFromFastboot;
}

UINT8
GetLicenseTermsLanguage (VOID)
{
  return mLicenseTermsLang;
}

VOID
SetLicenseTermsLanguage (IN UINT8 Lang)
{
  if (Lang >= PABL_UI_LANG_MAX) {
    mLicenseTermsLang = PABL_UI_LANG_ZH;
  } else {
    mLicenseTermsLang = Lang;
  }
}

BOOLEAN
GetPendingVbModeConfirmTarget (VOID)
{
  return mPendingVbModeTargetEnable;
}

STATIC VOID
SetModalOption (
  IN UINT32       OptIdx,
  IN CONST CHAR8 *Label,
  IN UINT32       Action
  )
{
  if (OptIdx >= ARRAY_SIZE (mModalState.Options)) {
    return;
  }
  ZeroMem (&mModalState.Options[OptIdx], sizeof (MENU_MSG_INFO));
  AsciiStrnCpyS (mModalState.Options[OptIdx].Msg,
                 sizeof (mModalState.Options[OptIdx].Msg),
                 (Label != NULL) ? Label : "",
                 sizeof (mModalState.Options[OptIdx].Msg) - 1U);
  mModalState.Options[OptIdx].ScaleFactorType = COMMON_FACTOR;
  mModalState.Options[OptIdx].FgColor = BGR_WHITE;
  mModalState.Options[OptIdx].BgColor = BGR_BLACK;
  mModalState.Options[OptIdx].Attribute = OPTION_ITEM;
  mModalState.Options[OptIdx].Action = Action;
}

STATIC VOID
AddModalParagraph (
  IN CONST CHAR8          *Text,
  IN PABL_MODAL_PARA_STYLE Style
  )
{
  UINT32 Idx = mModalState.ParaCount;

  if ((Text == NULL) || (Text[0] == '\0') ||
      (Idx >= CONFIRM_MAX_PARAGRAPHS)) {
    return;
  }

  AsciiStrnCpyS (mModalState.Paragraphs[Idx],
                 sizeof (mModalState.Paragraphs[Idx]),
                 Text,
                 sizeof (mModalState.Paragraphs[Idx]) - 1U);
  mModalState.ParaStyle[Idx] = Style;
  mModalState.ParaCount++;
}

STATIC INT32
MeasureOrDrawModalBody (
  IN OUT PABL_CANVAS_CTX *Ctx OPTIONAL,
  IN     INT32            BodyX,
  IN     INT32            BodyY,
  IN     INT32            BodyW,
  IN     INT32            BodyMaxH,
  IN     UINT32           FontPx,
  IN     BOOLEAN          MeasureOnly
  )
{
  INT32  CurY = BodyY;
  INT32  LineGap = (INT32)(FontPx / 5U);
  INT32  ParaGap = (INT32)((FontPx * 45U) / 100U);
  UINT32 i;

  if (LineGap < 3) {
    LineGap = 3;
  } else if (LineGap > 14) {
    LineGap = 14;
  }
  if (ParaGap < 10) {
    ParaGap = 10;
  } else if (ParaGap > 36) {
    ParaGap = 36;
  }

  for (i = 0U; i < mModalState.ParaCount; i++) {
    INT32                         RemH = 0;
    BOOLEAN                       Bold = FALSE;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL Col = PablRgb (0, 0, 0);
    INT32                         TextH;

    if (!MeasureOnly) {
      RemH = (BodyY + BodyMaxH) - CurY;
      if (RemH < (INT32)PablCanvasLineHeight (FontPx)) {
        break;
      }
    }

    switch (mModalState.ParaStyle[i]) {
    case PABL_MODAL_PARA_DANGER:
      Bold = TRUE;
      if (Ctx != NULL) {
        Col = Ctx->Theme.SemanticErr;
      }
      break;
    case PABL_MODAL_PARA_WARN:
      Bold = TRUE;
      if (Ctx != NULL) {
        Col = Ctx->Theme.SemanticWarn;
      }
      break;
    case PABL_MODAL_PARA_MUTED:
      Bold = FALSE;
      if (Ctx != NULL) {
        Col = Ctx->Theme.TextSecondary;
      }
      break;
    case PABL_MODAL_PARA_NORMAL:
    default:
      Bold = FALSE;
      if (Ctx != NULL) {
        Col = Ctx->Theme.TextPrimary;
      }
      break;
    }

    TextH = PablCanvasDrawTextWrapped (
        Ctx, BodyX, CurY, BodyW, MeasureOnly ? 0 : RemH,
        mModalState.Paragraphs[i], FontPx, Bold, Col, LineGap, MeasureOnly);
    CurY += TextH;
    if ((i + 1U) < mModalState.ParaCount) {
      CurY += ParaGap;
    }
  }

  return (CurY > BodyY) ? (CurY - BodyY) : 0;
}

STATIC EFI_STATUS
RenderModalCanvas (
  IN CONST OPTION_MENU_INFO *OptionMenuInfo
  )
{
  EFI_STATUS        Status;
  PABL_CANVAS_CTX   Ctx;
  DISPLAY_MENU_TYPE MenuType;
  BOOLEAN           IsTerms;
  UINT32            SelectedIdx;
  CONST CHAR8      *Breadcrumb;
  INT32             ContentX;
  INT32             ContentW;
  INT32             TopY;
  INT32             BottomLimitY;
  INT32             BtnH;
  INT32             BtnGap = 10;
  INT32             BtnStackH;
  INT32             BtnTopY;
  INT32             CardH;
  INT32             Pad;
  INT32             HdrH;
  INT32             BodyTopY;
  INT32             BodyAvailH;
  UINT32            BodyFontPx;

  if (OptionMenuInfo == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  MenuType = (DISPLAY_MENU_TYPE)OptionMenuInfo->Info.MenuType;
  IsTerms = (MenuType == DISPLAY_MENU_LICENSE_TERMS);
  SelectedIdx = OptionMenuInfo->Info.OptionIndex;

  Status = PablCanvasBeginFrame (!IsTerms, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  {
    BOOLEAN                       IsTermsReview = IsTerms && mLicenseTermsReviewMode;
    BOOLEAN                       IsDangerChrome = !IsTermsReview;
    UINT32                        LangOptIdx = IsTermsReview ? 1U : LICENSE_LANG_OPT_IDX;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardBorderCol =
        IsDangerChrome ? Ctx.Theme.AlertDangerBorder : Ctx.Theme.BorderStrong;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardHdrBgCol =
        IsDangerChrome ? Ctx.Theme.AlertDangerHdrBg : Ctx.Theme.CardHdrBg;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardHdrBorderCol =
        IsDangerChrome ? Ctx.Theme.AlertDangerBorder : Ctx.Theme.CardHdrBorder;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardTitleCol =
        IsDangerChrome ? Ctx.Theme.AlertDangerText : Ctx.Theme.TextPrimary;

    PablCanvasFillPageBackground (&Ctx);

    Breadcrumb = IsTerms
                     ? PablStrForLang (mLicenseTermsLang, STR_GUI_BC_TERMS)
                     : PablStr (STR_GUI_BC_CONFIRM);
    TopY = PablCanvasDrawBreedHeaderForLang (
        &Ctx,
        IsTerms ? mLicenseTermsLang : PablI18nGetLanguage (),
        Breadcrumb,
        NULL,
        IsDangerChrome);

    ContentX = Ctx.MarginX;
    ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
    BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY -
                   (Ctx.SplitSerialActive ? Ctx.BorderStrong : 0);

    /* Bottom rectangular main button(s): 1 in Terms Review mode, 2 stacked otherwise */
    {
      INT32 AvailH = BottomLimitY - TopY;
      BtnGap = (AvailH / 90 > 12) ? (AvailH / 90) : 12;
      if (BtnGap > 24) {
        BtnGap = 24;
      }
      BtnH = (INT32)(PablCanvasLineHeight (Ctx.FontTileTitlePx) * 2U) + 24;
      if (BtnH < ((AvailH * 7) / 100)) {
        BtnH = (AvailH * 7) / 100;
      }
      if (IsTermsReview) {
        if (BtnH > (AvailH / 5)) {
          BtnH = AvailH / 5;
        }
        if (BtnH < 36) {
          BtnH = 36;
        }
        BtnStackH = BtnH;
      } else {
        BtnStackH = (BtnH * 2) + BtnGap;
        if (BtnStackH > ((AvailH * 2) / 5)) {
          BtnH = (((AvailH * 2) / 5) - BtnGap) / 2;
          if (BtnH < 32) {
            BtnH = 32;
          }
          BtnStackH = (BtnH * 2) + BtnGap;
        }
      }
    }
    BtnTopY = BottomLimitY - BtnStackH;

    CardH = (BtnTopY - 14) - TopY;
    if (CardH < 90) {
      CardH = 90;
    }

    Pad = (ContentW / 44 > 14) ? (ContentW / 44) : 14;
    if (Pad > 56) {
      Pad = 56;
    }
    PablCanvasDrawBox (&Ctx, ContentX, TopY, ContentW, CardH,
                       Ctx.Theme.CardBg, CardBorderCol,
                       Ctx.BorderStrong);

    /* Card header bar (.license-hdr style, with top-right Language button on Terms) */
    {
      BOOLEAN IsPortrait = (Ctx.ScreenW < Ctx.ScreenH);
      UINT32  HdrFontPx = IsPortrait
                              ? ((Ctx.FontTileTitlePx * 5U) / 4U)
                              : Ctx.FontTileTitlePx;
      INT32   HdrPadX;
      INT32   HdrPadY;
      INT32   BodyPadX;
      INT32   BodyTopGap;

      if (HdrFontPx > Ctx.FontTitlePx) {
        HdrFontPx = Ctx.FontTitlePx;
      }
      if (HdrFontPx < Ctx.FontBodyPx) {
        HdrFontPx = Ctx.FontBodyPx;
      }

      HdrPadX = (INT32)(HdrFontPx / 3U);
      if (HdrPadX < 10) {
        HdrPadX = 10;
      } else if (HdrPadX > 24) {
        HdrPadX = 24;
      }
      HdrPadY = (INT32)(HdrFontPx / 4U);
      if (HdrPadY < 8) {
        HdrPadY = 8;
      } else if (HdrPadY > 18) {
        HdrPadY = 18;
      }

      HdrH = (INT32)PablCanvasLineHeight (HdrFontPx) + (HdrPadY * 2);
      PablCanvasDrawBox (&Ctx, ContentX + Pad, TopY + Pad, ContentW - (Pad * 2),
                         HdrH, CardHdrBgCol,
                         CardHdrBorderCol, Ctx.BorderThin);

      if (IsTerms) {
        INT32  LangBtnH = HdrH - 8;
        UINT32 LangBtnFontPx;
        INT32  LangBtnW;
        INT32  LangBtnX;
        INT32  LangBtnY;
        INT32  TitleMaxW;
        UINT32 TitleFontPx = HdrFontPx;

        if (LangBtnH < 24) {
          LangBtnH = 24;
        }
        LangBtnFontPx =
            (LangBtnH >= ((INT32)PablCanvasLineHeight (Ctx.FontTileTitlePx) + 24))
                ? Ctx.FontTileTitlePx
                : Ctx.FontBodyPx;
        LangBtnW = (INT32)PablCanvasMeasureText (
                       mModalState.Options[LangOptIdx].Msg,
                       LangBtnFontPx, TRUE) +
                   (Ctx.BorderStrong * 6) + (INT32)LangBtnFontPx;
        LangBtnX = ContentX + ContentW - Pad - LangBtnW - 4;
        LangBtnY = TopY + Pad + ((HdrH - LangBtnH) / 2);
        TitleMaxW = LangBtnX - (ContentX + Pad + HdrPadX + 10);

        if (TitleMaxW > 40) {
          while ((TitleFontPx > Ctx.FontBodyPx) &&
                 ((INT32)PablCanvasMeasureText (
                      mModalState.Title, TitleFontPx, TRUE) > TitleMaxW)) {
            TitleFontPx -= 2U;
          }
          PablCanvasDrawTextEllipsis (
              &Ctx, ContentX + Pad + HdrPadX,
              TopY + Pad + ((HdrH - (INT32)PablCanvasLineHeight (TitleFontPx)) / 2),
              TitleMaxW, mModalState.Title, TitleFontPx, TRUE,
              CardTitleCol);
        }
        PablCanvasDrawBreedButton (
            &Ctx, LangBtnX, LangBtnY, LangBtnW, LangBtnH,
            mModalState.Options[LangOptIdx].Msg,
            (SelectedIdx == LangOptIdx),
            FALSE, FALSE);
      } else {
        INT32  TitleMaxW = ContentW - (Pad * 2) - (HdrPadX * 2);
        UINT32 TitleFontPx = HdrFontPx;

        while ((TitleFontPx > Ctx.FontBodyPx) &&
               ((INT32)PablCanvasMeasureText (
                    mModalState.Title, TitleFontPx, TRUE) > TitleMaxW)) {
          TitleFontPx -= 2U;
        }
        PablCanvasDrawTextEllipsis (
            &Ctx, ContentX + Pad + HdrPadX,
            TopY + Pad + ((HdrH - (INT32)PablCanvasLineHeight (TitleFontPx)) / 2),
            TitleMaxW, mModalState.Title, TitleFontPx, TRUE,
            CardTitleCol);
      }

      BodyTopGap = (INT32)(HdrFontPx / 3U);
      if (BodyTopGap < 12) {
        BodyTopGap = 12;
      } else if (BodyTopGap > 28) {
        BodyTopGap = 28;
      }
      BodyPadX = Pad + HdrPadX;
      BodyTopY = TopY + Pad + HdrH + BodyTopGap;
      BodyAvailH = (TopY + CardH - Pad) - BodyTopY;
      if (BodyAvailH > 20) {
        INT32 BodyW = ContentW - (BodyPadX * 2);
        if (IsTerms) {
          BodyFontPx = IsPortrait
                           ? ((Ctx.FontTileTitlePx * 11U) / 10U)
                           : Ctx.FontTileTitlePx;
        } else {
          BodyFontPx = HdrFontPx;
        }
        if (BodyFontPx > HdrFontPx) {
          BodyFontPx = HdrFontPx;
        }
        if (BodyFontPx < Ctx.FontBodyPx) {
          BodyFontPx = Ctx.FontBodyPx;
        }
        while (BodyFontPx > 12U) {
          INT32 NeededH = MeasureOrDrawModalBody (
              &Ctx, ContentX + BodyPadX, BodyTopY, BodyW,
              0, BodyFontPx, TRUE);
          if (NeededH <= BodyAvailH) {
            break;
          }
          BodyFontPx -= 2U;
        }
        MeasureOrDrawModalBody (&Ctx, ContentX + BodyPadX, BodyTopY,
                                BodyW, BodyAvailH,
                                BodyFontPx, FALSE);
      }
    }

    if (IsTermsReview) {
      PablCanvasDrawBreedButton (
          &Ctx, ContentX, BtnTopY, ContentW, BtnH,
          mModalState.Options[0].Msg,
          (SelectedIdx == 0U),
          FALSE,
          FALSE);
    } else {
      BOOLEAN AcceptWaiting = IsTerms && (ComputeLicenseTermsRemainingSec () > 0U);
      BOOLEAN SecondIsDanger = !IsTerms;

      PablCanvasDrawBreedButton (
          &Ctx, ContentX, BtnTopY, ContentW, BtnH,
          mModalState.Options[0].Msg,
          (SelectedIdx == 0U),
          FALSE,
          FALSE);

      PablCanvasDrawBreedButton (
          &Ctx, ContentX, BtnTopY + BtnH + BtnGap, ContentW, BtnH,
          mModalState.Options[1].Msg,
          (SelectedIdx == 1U),
          SecondIsDanger,
          AcceptWaiting);
    }
  }

  return PablCanvasEndFrame (&Ctx);
}

STATIC EFI_STATUS
BindAndRenderModal (
  IN OUT OPTION_MENU_INFO *OptionMenuInfo,
  IN     DISPLAY_MENU_TYPE MenuType,
  IN     UINT32            OptionCount,
  IN     UINT32            InitialOptionIndex
  )
{
  UINT32 i;

  if ((OptionMenuInfo == NULL) || (OptionCount < 2U) || (OptionCount > 3U)) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (&OptionMenuInfo->Info, sizeof (MENU_OPTION_ITEM_INFO));
  OptionMenuInfo->Info.MsgInfo = mModalState.Options;
  OptionMenuInfo->Info.MenuType = MenuType;
  OptionMenuInfo->Info.OptionNum = OptionCount;
  for (i = 0U; i < OptionCount; i++) {
    OptionMenuInfo->Info.OptionItems[i] = i;
  }
  OptionMenuInfo->Info.OptionIndex =
      (InitialOptionIndex < OptionCount) ? InitialOptionIndex : 0U;

  return RenderModalCanvas (OptionMenuInfo);
}

EFI_STATUS
RefreshUnlockConfirmSelection (
  IN OPTION_MENU_INFO *OptionMenuInfo
  )
{
  if (OptionMenuInfo == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  return RenderModalCanvas (OptionMenuInfo);
}

STATIC VOID
TrimLeadingTrailingNewlines (
  OUT CHAR8       *Dst,
  IN  UINTN        DstSize,
  IN  CONST CHAR8 *Src
  )
{
  UINTN Len;
  UINTN Start = 0U;

  if ((Dst == NULL) || (DstSize == 0U)) {
    return;
  }
  Dst[0] = '\0';
  if (Src == NULL) {
    return;
  }

  Len = AsciiStrLen (Src);
  while ((Start < Len) && ((Src[Start] == '\n') || (Src[Start] == '\r'))) {
    Start++;
  }
  while ((Len > Start) &&
         ((Src[Len - 1U] == '\n') || (Src[Len - 1U] == '\r'))) {
    Len--;
  }
  if (Len > Start) {
    AsciiStrnCpyS (Dst, DstSize, Src + Start, Len - Start);
  }
}

STATIC EFI_STATUS
UnlockMenuShowScreen (
  IN OUT OPTION_MENU_INFO *OptionMenuInfo,
  IN     INTN              Type,
  IN     BOOLEAN           Value
  )
{
  DISPLAY_MENU_TYPE MenuType = DISPLAY_MENU_UNLOCK;
  CHAR8             Buf[MAX_MSG_SIZE];

  ZeroMem (&mModalState, sizeof (mModalState));
  AsciiStrnCpyS (mModalState.Title, sizeof (mModalState.Title),
                 PablStr (STR_GUI_WARN_HEADER),
                 sizeof (mModalState.Title) - 1U);

#ifdef WEAR_OS
  if (Value) {
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_WEAR_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_WEAR_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_WEAR_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);
  } else {
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_WEAR_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_WEAR_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_WEAR_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);
  }
#else
  if (Value) {
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_UNLOCK_P4));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);
  } else {
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_LOCK_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);
  }
#endif

  if (Value) {
    SetModalOption (0U, PablStr (STR_UNLOCK_OPT_NO), RESTART);
    SetModalOption (1U, PablStr (STR_UNLOCK_OPT_YES), RECOVER);
  } else {
    SetModalOption (0U, PablStr (STR_LOCK_OPT_NO), RESTART);
    SetModalOption (1U, PablStr (STR_LOCK_OPT_YES), RECOVER);
  }

  if (Type == UNLOCK) {
    MenuType = Value ? DISPLAY_MENU_UNLOCK : DISPLAY_MENU_LOCK;
  } else if (Type == UNLOCK_CRITICAL) {
    MenuType = Value ? DISPLAY_MENU_UNLOCK_CRITICAL : DISPLAY_MENU_LOCK_CRITICAL;
  }

  return BindAndRenderModal (OptionMenuInfo, MenuType, CONFIRM_OPTION_NUM, 0U);
}

EFI_STATUS
DisplayUnlockMenu (INTN Type, BOOLEAN Value)
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    DEBUG ((EFI_D_INFO, "Display menu is not enabled!\n"));
    return EFI_NOT_STARTED;
  }

  OptionMenuInfo = &gMenuInfo;
  SuspendFastbootMenuDisplay ();
  DrawMenuInit ();

  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;
  Status = UnlockMenuShowScreen (OptionMenuInfo, Type, Value);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to show %a menu on screen: %r\n",
            Value ? "Unlock" : "Lock", Status));
    return Status;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  return Status;
}

EFI_STATUS
DisplayRpmbConfirmMenu (
  IN DISPLAY_MENU_TYPE MenuType,
  IN CONST CHAR8      *CurrentRegion OPTIONAL,
  IN CONST CHAR8      *TargetRegion OPTIONAL
  )
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;
  CHAR8             Buf[MAX_MSG_SIZE];
  CHAR8             RawFmt[MAX_MSG_SIZE];

  if ((MenuType != DISPLAY_MENU_RPMB_RESET_ROLLBACK) &&
      (MenuType != DISPLAY_MENU_RPMB_TOGGLE_REGION)) {
    return EFI_INVALID_PARAMETER;
  }
  if (MenuType == DISPLAY_MENU_RPMB_TOGGLE_REGION) {
    if ((CurrentRegion == NULL) || (CurrentRegion[0] == '\0') ||
        (TargetRegion == NULL) || (TargetRegion[0] == '\0')) {
      return EFI_INVALID_PARAMETER;
    }
  }
  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }

  ZeroMem (&mModalState, sizeof (mModalState));
  AsciiStrnCpyS (mModalState.Title, sizeof (mModalState.Title),
                 PablStr (STR_GUI_WARN_HEADER),
                 sizeof (mModalState.Title) - 1U);

  if (MenuType == DISPLAY_MENU_RPMB_RESET_ROLLBACK) {
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_RPMB_RESET_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_WARN);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_RPMB_RESET_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_RPMB_RESET_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);

    SetModalOption (0U, PablStr (STR_RPMB_RESET_NO), RPMB_CONFIRM_CANCEL);
    SetModalOption (1U, PablStr (STR_RPMB_RESET_YES), RPMB_CONFIRM_RESET_ROLLBACK);
  } else {
    AsciiSPrint (RawFmt, sizeof (RawFmt), PablStr (STR_RPMB_REGION_P1_FMT),
                 CurrentRegion, TargetRegion);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), RawFmt);
    AddModalParagraph (Buf, PABL_MODAL_PARA_WARN);

    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_RPMB_REGION_P2));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
    TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_RPMB_REGION_P3));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);

    SetModalOption (0U, PablStr (STR_RPMB_REGION_NO), RPMB_CONFIRM_CANCEL);
    AsciiSPrint (RawFmt, sizeof (RawFmt), PablStr (STR_RPMB_REGION_YES_FMT),
                 TargetRegion);
    SetModalOption (1U, RawFmt, RPMB_CONFIRM_TOGGLE_REGION);
  }

  OptionMenuInfo = &gMenuInfo;
  SuspendFastbootMenuDisplay ();
  DrawMenuInit ();

  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;
  Status = BindAndRenderModal (OptionMenuInfo, MenuType, CONFIRM_OPTION_NUM, 0U);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to show RPMB confirm menu on screen: %r\n", Status));
    return Status;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  return Status;
}

EFI_STATUS
DisplayVbModeConfirmMenu (
  IN DISPLAY_MENU_TYPE MenuType,
  IN BOOLEAN           TargetEnable
  )
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;
  CHAR8             Buf[MAX_MSG_SIZE];

  if ((MenuType != DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH) &&
      (MenuType != DISPLAY_MENU_CONFIRM_NOAVB_ORANGE)) {
    return EFI_INVALID_PARAMETER;
  }
  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }

  mPendingVbModeTargetEnable = TargetEnable;
  ZeroMem (&mModalState, sizeof (mModalState));
  AsciiStrnCpyS (mModalState.Title, sizeof (mModalState.Title),
                 PablStr (STR_GUI_WARN_HEADER),
                 sizeof (mModalState.Title) - 1U);

  if (MenuType == DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH) {
    TrimLeadingTrailingNewlines (
        Buf, sizeof (Buf),
        PablStr (TargetEnable ? STR_VBMODE_AVB2_EN_P1 : STR_VBMODE_AVB2_DIS_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
  } else {
    TrimLeadingTrailingNewlines (
        Buf, sizeof (Buf),
        PablStr (TargetEnable ? STR_VBMODE_NOAVB_ORANGE_EN_P1
                              : STR_VBMODE_NOAVB_ORANGE_DIS_P1));
    AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);
  }

  TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_VBMODE_DATA_WARN_P2));
  AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
  TrimLeadingTrailingNewlines (Buf, sizeof (Buf), PablStr (STR_VBMODE_CONFIRM_P3));
  AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);

  SetModalOption (0U, PablStr (STR_VBMODE_CONFIRM_NO), VB_MODE_CONFIRM_CANCEL);
  if (MenuType == DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH) {
    SetModalOption (1U,
                    PablStr (TargetEnable ? STR_VBMODE_AVB2_YES_ON
                                          : STR_VBMODE_AVB2_YES_OFF),
                    VB_MODE_CONFIRM_APPLY);
  } else {
    SetModalOption (1U,
                    PablStr (TargetEnable ? STR_VBMODE_NOAVB_ORANGE_YES_ON
                                          : STR_VBMODE_NOAVB_ORANGE_YES_OFF),
                    VB_MODE_CONFIRM_APPLY);
  }

  OptionMenuInfo = &gMenuInfo;
  SuspendFastbootMenuDisplay ();
  DrawMenuInit ();

  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;
  Status = BindAndRenderModal (OptionMenuInfo, MenuType, CONFIRM_OPTION_NUM, 0U);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "Unable to show VB mode confirm menu on screen: %r\n",
            Status));
    return Status;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  return Status;
}

STATIC VOID
FormatLicenseAcceptButtonLabel (
  IN UINT32 RemSec
  )
{
  CHAR8 AcceptBuf[MAX_MSG_SIZE];

  if (RemSec > 0U) {
    AsciiSPrint (AcceptBuf, sizeof (AcceptBuf),
                 PablStrForLang (mLicenseTermsLang, STR_TERMS_OPT_ACCEPT_WAIT_FMT),
                 RemSec);
  } else {
    AsciiStrnCpyS (AcceptBuf, sizeof (AcceptBuf),
                   PablStrForLang (mLicenseTermsLang, STR_TERMS_OPT_ACCEPT),
                   sizeof (AcceptBuf) - 1U);
  }
  SetModalOption (LICENSE_ACCEPT_OPT_IDX, AcceptBuf, LICENSE_TERMS_ACCEPT);
}

STATIC EFI_STATUS
RenderLicenseTermsScreen (
  IN OUT OPTION_MENU_INFO *OptionMenuInfo,
  IN     UINT32            InitialOptionIndex
  )
{
  UINT32 RemSec = mLicenseTermsReviewMode ? 0U : ComputeLicenseTermsRemainingSec ();
  CHAR8  Buf[MAX_MSG_SIZE];

  ZeroMem (&mModalState, sizeof (mModalState));
  TrimLeadingTrailingNewlines (
      mModalState.Title, sizeof (mModalState.Title),
      PablStrForLang (mLicenseTermsLang, STR_TERMS_TITLE));

  TrimLeadingTrailingNewlines (
      Buf, sizeof (Buf),
      PablStrForLang (mLicenseTermsLang, STR_TERMS_P1));
  AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);

  TrimLeadingTrailingNewlines (
      Buf, sizeof (Buf),
      PablStrForLang (mLicenseTermsLang, STR_TERMS_P2));
  AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);

  TrimLeadingTrailingNewlines (
      Buf, sizeof (Buf),
      PablStrForLang (mLicenseTermsLang, STR_TERMS_P3));
  AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);

  TrimLeadingTrailingNewlines (
      Buf, sizeof (Buf),
      PablStrForLang (mLicenseTermsLang, STR_TERMS_P4));
  AddModalParagraph (Buf, PABL_MODAL_PARA_NORMAL);

  if (mLicenseTermsReviewMode) {
    TrimLeadingTrailingNewlines (
        Buf, sizeof (Buf),
        PablStrForLang (mLicenseTermsLang, STR_TERMS_REVIEW_HINT));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);

    SetModalOption (0U,
                    PablStrForLang (mLicenseTermsLang, STR_GUI_BTN_BACK_SETTINGS),
                    LICENSE_TERMS_CLOSE);
    SetModalOption (1U,
                    PablStrForLang (mLicenseTermsLang, STR_GUI_TERMS_LANG_BTN),
                    LICENSE_TERMS_TOGGLE_LANG);

    mLicenseTermsLastRemSec = 0U;
    return BindAndRenderModal (OptionMenuInfo, DISPLAY_MENU_LICENSE_TERMS,
                               2U, InitialOptionIndex);
  }

  if (mLicenseTermsPersistFailed) {
    TrimLeadingTrailingNewlines (
        Buf, sizeof (Buf),
        PablStrForLang (mLicenseTermsLang, STR_TERMS_SAVE_FAILED));
    AddModalParagraph (Buf, PABL_MODAL_PARA_DANGER);
  } else {
    TrimLeadingTrailingNewlines (
        Buf, sizeof (Buf),
        PablStrForLang (mLicenseTermsLang, STR_TERMS_HINT));
    AddModalParagraph (Buf, PABL_MODAL_PARA_MUTED);
  }

  SetModalOption (0U,
                  PablStrForLang (mLicenseTermsLang, STR_TERMS_OPT_DECLINE),
                  LICENSE_TERMS_DECLINE);
  FormatLicenseAcceptButtonLabel (RemSec);
  SetModalOption (LICENSE_LANG_OPT_IDX,
                  PablStrForLang (mLicenseTermsLang, STR_GUI_TERMS_LANG_BTN),
                  LICENSE_TERMS_TOGGLE_LANG);

  mLicenseTermsLastRemSec = RemSec;
  return BindAndRenderModal (OptionMenuInfo, DISPLAY_MENU_LICENSE_TERMS,
                             LICENSE_OPTION_NUM, InitialOptionIndex);
}

EFI_STATUS
DisplayLicenseTermsMenu (IN BOOLEAN FromFastbootMenu)
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }

  mLicenseTermsReviewMode = FALSE;
  mLicenseTermsFromFastboot = FromFastbootMenu;
  SetLicenseTermsLanguage (FromFastbootMenu ? PablI18nGetLanguage ()
                                            : PABL_UI_LANG_ZH);
  mLicenseTermsStartMs = GetTimerCountms ();
  mLicenseTermsLastRemSec = 0xFFFFFFFFU;
  mLicenseTermsPersistFailed = FALSE;

  OptionMenuInfo = &gMenuInfo;
  if (FromFastbootMenu) {
    SuspendFastbootMenuDisplay ();
  }
  SetScreenLogTemporarySuppress (TRUE);
  DrawMenuInit ();

  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;
  Status = RenderLicenseTermsScreen (OptionMenuInfo, 0U);
  if (Status != EFI_SUCCESS) {
    SetScreenLogTemporarySuppress (FALSE);
    DEBUG ((EFI_D_ERROR, "Unable to show license terms menu on screen: %r\n",
            Status));
    return Status;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  return Status;
}

EFI_STATUS
DisplayLicenseTermsReviewMenu (VOID)
{
  EFI_STATUS        Status;
  OPTION_MENU_INFO *OptionMenuInfo;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }

  mLicenseTermsReviewMode = TRUE;
  mLicenseTermsFromFastboot = TRUE;
  SetLicenseTermsLanguage (PablI18nGetLanguage ());
  mLicenseTermsStartMs = 0ULL;
  mLicenseTermsLastRemSec = 0U;
  mLicenseTermsPersistFailed = FALSE;

  OptionMenuInfo = &gMenuInfo;
  SuspendFastbootMenuDisplay ();
  SetScreenLogTemporarySuppress (TRUE);
  DrawMenuInit ();

  OptionMenuInfo->LastMenuType = OptionMenuInfo->Info.MenuType;
  Status = RenderLicenseTermsScreen (OptionMenuInfo, 0U);
  if (Status != EFI_SUCCESS) {
    mLicenseTermsReviewMode = FALSE;
    SetScreenLogTemporarySuppress (FALSE);
    DEBUG ((EFI_D_ERROR,
            "Unable to show license terms review screen: %r\n",
            Status));
    return Status;
  }

  MenuKeysDetectionInit (OptionMenuInfo);
  return Status;
}

EFI_STATUS
RefreshLicenseTermsLanguage (IN OPTION_MENU_INFO *OptionMenuInfo)
{
  UINT32 SavedIndex = 0U;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    return EFI_NOT_STARTED;
  }
  if (OptionMenuInfo == NULL) {
    OptionMenuInfo = &gMenuInfo;
  }
  SavedIndex = OptionMenuInfo->Info.OptionIndex;
  return RenderLicenseTermsScreen (OptionMenuInfo, SavedIndex);
}

VOID
ShowLicenseTermsPersistError (IN OPTION_MENU_INFO *OptionMenuInfo)
{
  UINT32 SavedIndex = 0U;

  if (!IsEnableDisplayMenuFlagSupported ()) {
    return;
  }
  if (OptionMenuInfo == NULL) {
    OptionMenuInfo = &gMenuInfo;
  }
  SavedIndex = OptionMenuInfo->Info.OptionIndex;
  mLicenseTermsPersistFailed = TRUE;
  RenderLicenseTermsScreen (OptionMenuInfo, SavedIndex);
}

VOID
UpdateLicenseTermsCountdown (IN OPTION_MENU_INFO *OptionMenuInfo)
{
  UINT32 RemSec;

  if ((OptionMenuInfo == NULL) ||
      mLicenseTermsReviewMode ||
      (OptionMenuInfo->Info.MenuType != DISPLAY_MENU_LICENSE_TERMS) ||
      (OptionMenuInfo->Info.MsgInfo != mModalState.Options)) {
    return;
  }

  RemSec = ComputeLicenseTermsRemainingSec ();
  if (RemSec == mLicenseTermsLastRemSec) {
    return;
  }

  mLicenseTermsLastRemSec = RemSec;
  FormatLicenseAcceptButtonLabel (RemSec);
  RenderModalCanvas (OptionMenuInfo);
}
