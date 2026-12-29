/*
 * Copyright (c) 2026 PABL-FB Contributors. All rights reserved.
 * SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DrawUI.h>
#include <Library/FastbootMenu.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/PcdLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/EFIPmicRtc.h>
#include <Protocol/GraphicsOutput.h>

#include "PablLogoVector.h"

#define PABL_FBCON_FONT_HEIGHT 12U

STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL *mCanvasBuf = NULL;
STATIC UINT32                         mCanvasBufW = 0U;
STATIC UINT32                         mCanvasBufH = 0U;

STATIC INT32
ClampI32 (IN INT32 Val, IN INT32 Lo, IN INT32 Hi)
{
  if (Val < Lo) {
    return Lo;
  }
  if (Val > Hi) {
    return Hi;
  }
  return Val;
}

STATIC UINT32
ClampU32 (IN UINT32 Val, IN UINT32 Lo, IN UINT32 Hi)
{
  if (Val < Lo) {
    return Lo;
  }
  if (Val > Hi) {
    return Hi;
  }
  return Val;
}

BOOLEAN
PablDecodeUtf8Next (
  IN     CONST CHAR8 *Str,
  IN OUT UINTN       *BytePos,
  IN     UINTN        ByteLen,
  OUT    UINT32      *OutCp
  )
{
  UINTN Pos;
  UINT8 B0;

  if ((Str == NULL) || (BytePos == NULL) || (OutCp == NULL) ||
      (*BytePos >= ByteLen)) {
    return FALSE;
  }

  Pos = *BytePos;
  B0 = (UINT8)Str[Pos];
  if (B0 < 0x80U) {
    *OutCp = B0;
    *BytePos = Pos + 1U;
    return TRUE;
  }

  if ((B0 & 0xE0U) == 0xC0U) {
    if ((Pos + 1U) < ByteLen) {
      UINT8 B1 = (UINT8)Str[Pos + 1U];
      if ((B1 & 0xC0U) == 0x80U) {
        UINT32 Cp = ((UINT32)(B0 & 0x1FU) << 6U) | (UINT32)(B1 & 0x3FU);
        if (Cp >= 0x80U) {
          *OutCp = Cp;
          *BytePos = Pos + 2U;
          return TRUE;
        }
      }
    }
  } else if ((B0 & 0xF0U) == 0xE0U) {
    if ((Pos + 2U) < ByteLen) {
      UINT8 B1 = (UINT8)Str[Pos + 1U];
      UINT8 B2 = (UINT8)Str[Pos + 2U];
      if (((B1 & 0xC0U) == 0x80U) && ((B2 & 0xC0U) == 0x80U)) {
        UINT32 Cp = ((UINT32)(B0 & 0x0FU) << 12U) |
                    ((UINT32)(B1 & 0x3FU) << 6U) |
                    (UINT32)(B2 & 0x3FU);
        if ((Cp >= 0x800U) && ((Cp < 0xD800U) || (Cp > 0xDFFFU))) {
          *OutCp = Cp;
          *BytePos = Pos + 3U;
          return TRUE;
        }
      }
    }
  } else if ((B0 & 0xF8U) == 0xF0U) {
    if ((Pos + 3U) < ByteLen) {
      UINT8 B1 = (UINT8)Str[Pos + 1U];
      UINT8 B2 = (UINT8)Str[Pos + 2U];
      UINT8 B3 = (UINT8)Str[Pos + 3U];
      if (((B1 & 0xC0U) == 0x80U) &&
          ((B2 & 0xC0U) == 0x80U) &&
          ((B3 & 0xC0U) == 0x80U)) {
        UINT32 Cp = ((UINT32)(B0 & 0x07U) << 18U) |
                    ((UINT32)(B1 & 0x3FU) << 12U) |
                    ((UINT32)(B2 & 0x3FU) << 6U) |
                    (UINT32)(B3 & 0x3FU);
        if ((Cp >= 0x10000U) && (Cp <= 0x10FFFFU)) {
          *OutCp = Cp;
          *BytePos = Pos + 4U;
          return TRUE;
        }
      }
    }
  }

  *OutCp = 0xFFFDU;
  *BytePos = Pos + 1U;
  return TRUE;
}

BOOLEAN
PablQueryRtcLocalTime (
  OUT UINT32 *OutHour OPTIONAL,
  OUT UINT32 *OutMin OPTIONAL
  )
{
  EFI_STATUS                  Status;
  PABL_RTC_ANCHOR             Anchor;
  EFI_QCOM_PMIC_RTC_PROTOCOL *PmicRtc = NULL;
  UINT32                      CurRtcSec = 0U;
  UINT64                      ElapsedRtcSec;
  INT64                       CurLocalSec;
  UINT64                      SecOfDay;

  if (OutHour != NULL) {
    *OutHour = 0U;
  }
  if (OutMin != NULL) {
    *OutMin = 0U;
  }

  Status = ReadPostAblRtcAnchor (&Anchor);
  if (EFI_ERROR (Status)) {
    return FALSE;
  }

  Status = gBS->LocateProtocol (&gQcomPmicRtcProtocolGuid, NULL,
                                (VOID **)&PmicRtc);
  if (EFI_ERROR (Status) || (PmicRtc == NULL) ||
      (PmicRtc->GetTimeValueRaw == NULL)) {
    return FALSE;
  }

  Status = PmicRtc->GetTimeValueRaw (0U, &CurRtcSec);
  if (EFI_ERROR (Status) || (CurRtcSec == 0U) ||
      (CurRtcSec < Anchor.AnchorRtcRaw)) {
    return FALSE;
  }

  ElapsedRtcSec = (UINT64)(CurRtcSec - Anchor.AnchorRtcRaw);
  if (ElapsedRtcSec > (10ULL * 365ULL * 86400ULL)) {
    return FALSE;
  }

  CurLocalSec = Anchor.AnchorUtcSec +
                (INT64)ElapsedRtcSec +
                (INT64)Anchor.TzOffsetSec;
  if (CurLocalSec < 0) {
    return FALSE;
  }

  DivU64x64Remainder ((UINT64)CurLocalSec, 86400ULL, &SecOfDay);
  if (OutHour != NULL) {
    *OutHour = (UINT32)DivU64x32 (SecOfDay, 3600U);
  }
  if (OutMin != NULL) {
    UINT32 RemSec = 0U;
    DivU64x32Remainder (SecOfDay, 3600U, &RemSec);
    *OutMin = RemSec / 60U;
  }
  return TRUE;
}

PABL_THEME_MODE
PablResolveThemeMode (
  IN BOOLEAN HasRtcTime,
  IN UINT32  RtcHour
  )
{
  UINT8 ColorMode = GetColorModeConfig ();

  if (ColorMode == PABL_COLOR_MODE_DARK) {
    return PABL_THEME_DARK;
  }
  if (ColorMode == PABL_COLOR_MODE_LIGHT) {
    return PABL_THEME_LIGHT;
  }
  return (HasRtcTime && (RtcHour >= 7U) && (RtcHour < 18U))
             ? PABL_THEME_LIGHT
             : PABL_THEME_DARK;
}

VOID
PablBuildThemePalette (
  IN  PABL_THEME_MODE     Mode,
  OUT PABL_THEME_PALETTE *OutPalette
  )
{
  if (OutPalette == NULL) {
    return;
  }

  ZeroMem (OutPalette, sizeof (*OutPalette));
  OutPalette->Mode = Mode;

  if (Mode == PABL_THEME_LIGHT) {
    /* Breed WebUI minimalist light console palette (07:00..17:59 with RTC) */
    OutPalette->PageBg            = PablRgb (0xEF, 0xEF, 0xEF);
    OutPalette->CardBg            = PablRgb (0xFF, 0xFF, 0xFF);
    OutPalette->CardHdrBg         = PablRgb (0xDD, 0xDD, 0xDD);
    OutPalette->CardHdrBorder     = PablRgb (0xAA, 0xAA, 0xAA);
    OutPalette->TableKeyBg        = PablRgb (0xF6, 0xF6, 0xF6);
    OutPalette->BtnBg             = PablRgb (0xE4, 0xE4, 0xE4);
    OutPalette->BtnBorder         = PablRgb (0x55, 0x55, 0x55);
    OutPalette->BorderStrong      = PablRgb (0x33, 0x33, 0x33);
    OutPalette->BorderNormal      = PablRgb (0x88, 0x88, 0x88);
    OutPalette->BorderSubtle      = PablRgb (0xCC, 0xCC, 0xCC);
    OutPalette->TextPrimary       = PablRgb (0x11, 0x11, 0x11);
    OutPalette->TextSecondary     = PablRgb (0x55, 0x55, 0x55);
    OutPalette->TextMuted         = PablRgb (0x80, 0x80, 0x80);
    OutPalette->FocusBg           = PablRgb (0x0B, 0x4A, 0x8B);
    OutPalette->FocusBorder       = PablRgb (0x11, 0x11, 0x11);
    OutPalette->FocusStartBg      = PablRgb (0x0D, 0x5C, 0x28);
    OutPalette->FocusStartBorder  = PablRgb (0x11, 0x11, 0x11);
    OutPalette->FocusDangerBg     = PablRgb (0x8B, 0x1A, 0x1A);
    OutPalette->FocusDangerBorder = PablRgb (0x33, 0x00, 0x00);
    OutPalette->FocusText            = PablRgb (0xFF, 0xFF, 0xFF);
    OutPalette->FocusSubText         = PablRgb (0xD8, 0xEA, 0xFF);
    OutPalette->TileInvertBg         = PablRgb (0x18, 0x18, 0x18);
    OutPalette->TileInvertBorder     = PablRgb (0x00, 0x00, 0x00);
    OutPalette->TileInvertText       = PablRgb (0xFF, 0xFF, 0xFF);
    OutPalette->TileInvertSubText    = PablRgb (0xC4, 0xC4, 0xC4);
    OutPalette->TileInvertPillBg     = PablRgb (0x2A, 0x2A, 0x2A);
    OutPalette->TileInvertPillBorder = PablRgb (0x66, 0x66, 0x66);
    OutPalette->SemanticOk           = PablRgb (0x00, 0x77, 0x00);
    OutPalette->SemanticWarn      = PablRgb (0xB5, 0x50, 0x00);
    OutPalette->SemanticErr       = PablRgb (0xBB, 0x00, 0x00);
    OutPalette->SemanticInfo      = PablRgb (0x0B, 0x4A, 0x8B);
    OutPalette->AlertWarnBg       = PablRgb (0xFF, 0xF6, 0xE6);
    OutPalette->AlertWarnBorder   = PablRgb (0xD4, 0x88, 0x06);
    OutPalette->AlertDangerHdrBg  = PablRgb (0xFB, 0xEA, 0xEA);
    OutPalette->AlertDangerBorder = PablRgb (0x8B, 0x1A, 0x1A);
    OutPalette->AlertDangerText   = PablRgb (0x7A, 0x0E, 0x0E);
  } else {
    /* Pure black (#000000) dark Breed console palette matching first screen */
    OutPalette->PageBg            = PablRgb (0x00, 0x00, 0x00);
    OutPalette->CardBg            = PablRgb (0x11, 0x11, 0x11);
    OutPalette->CardHdrBg         = PablRgb (0x1D, 0x1D, 0x1D);
    OutPalette->CardHdrBorder     = PablRgb (0x48, 0x48, 0x48);
    OutPalette->TableKeyBg        = PablRgb (0x17, 0x17, 0x17);
    OutPalette->BtnBg             = PablRgb (0x19, 0x19, 0x19);
    OutPalette->BtnBorder         = PablRgb (0x5A, 0x5A, 0x5A);
    OutPalette->BorderStrong      = PablRgb (0x62, 0x62, 0x62);
    OutPalette->BorderNormal      = PablRgb (0x3D, 0x3D, 0x3D);
    OutPalette->BorderSubtle      = PablRgb (0x2B, 0x2B, 0x2B);
    OutPalette->TextPrimary       = PablRgb (0xF0, 0xF0, 0xF0);
    OutPalette->TextSecondary     = PablRgb (0xA4, 0xA4, 0xA4);
    OutPalette->TextMuted         = PablRgb (0x70, 0x70, 0x70);
    OutPalette->FocusBg           = PablRgb (0x10, 0x2B, 0x4A);
    OutPalette->FocusBorder       = PablRgb (0x58, 0xA6, 0xFF);
    OutPalette->FocusStartBg      = PablRgb (0x0C, 0x2D, 0x19);
    OutPalette->FocusStartBorder  = PablRgb (0x00, 0xE6, 0x40);
    OutPalette->FocusDangerBg     = PablRgb (0x3C, 0x10, 0x10);
    OutPalette->FocusDangerBorder = PablRgb (0xFF, 0x55, 0x55);
    OutPalette->FocusText            = PablRgb (0xFF, 0xFF, 0xFF);
    OutPalette->FocusSubText         = PablRgb (0xCE, 0xE5, 0xFF);
    OutPalette->TileInvertBg         = PablRgb (0xEF, 0xEF, 0xEF);
    OutPalette->TileInvertBorder     = PablRgb (0xFF, 0xFF, 0xFF);
    OutPalette->TileInvertText       = PablRgb (0x11, 0x11, 0x11);
    OutPalette->TileInvertSubText    = PablRgb (0x4A, 0x4A, 0x4A);
    OutPalette->TileInvertPillBg     = PablRgb (0xDC, 0xDC, 0xDC);
    OutPalette->TileInvertPillBorder = PablRgb (0x66, 0x66, 0x66);
    OutPalette->SemanticOk           = PablRgb (0x00, 0xDD, 0x44);
    OutPalette->SemanticWarn      = PablRgb (0xFF, 0xB0, 0x20);
    OutPalette->SemanticErr       = PablRgb (0xFF, 0x4D, 0x4D);
    OutPalette->SemanticInfo      = PablRgb (0x58, 0xA6, 0xFF);
    OutPalette->AlertWarnBg       = PablRgb (0x1F, 0x17, 0x08);
    OutPalette->AlertWarnBorder   = PablRgb (0xC4, 0x84, 0x0C);
    OutPalette->AlertDangerHdrBg  = PablRgb (0x2A, 0x10, 0x10);
    OutPalette->AlertDangerBorder = PablRgb (0xA8, 0x32, 0x32);
    OutPalette->AlertDangerText   = PablRgb (0xFF, 0x88, 0x88);
  }
}

EFI_GRAPHICS_OUTPUT_BLT_PIXEL
PablCanvasMapSemanticColor (
  IN CONST PABL_THEME_PALETTE *Theme,
  IN UINT32                    LegacyBgrColor
  )
{
  if (Theme == NULL) {
    return PablRgb (0xFF, 0xFF, 0xFF);
  }

  switch (LegacyBgrColor) {
  case BGR_GREEN:
    return Theme->SemanticOk;
  case BGR_YELLOW:
  case BGR_ORANGE:
    return Theme->SemanticWarn;
  case BGR_RED:
    return Theme->SemanticErr;
  case BGR_CYAN:
  case BGR_LIGHTBLUE:
  case BGR_BLUE:
    return Theme->SemanticInfo;
  case BGR_SILVER:
    return Theme->TextMuted;
  case BGR_BLACK:
    return Theme->PageBg;
  case BGR_WHITE:
  default:
    return Theme->TextPrimary;
  }
}

EFI_STATUS
PablCanvasEnsureReady (
  VOID
  )
{
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop = PablGetGraphicsOutput ();
  UINT32                        W;
  UINT32                        H;
  UINT64                        TotalPx;

  if ((Gop == NULL) || (Gop->Mode == NULL) || (Gop->Mode->Info == NULL)) {
    return EFI_NOT_FOUND;
  }

  W = Gop->Mode->Info->HorizontalResolution;
  H = Gop->Mode->Info->VerticalResolution;
  if ((W == 0U) || (H == 0U)) {
    return EFI_UNSUPPORTED;
  }

  if ((mCanvasBuf != NULL) && (mCanvasBufW == W) && (mCanvasBufH == H)) {
    return EFI_SUCCESS;
  }

  if (mCanvasBuf != NULL) {
    FreePool (mCanvasBuf);
    mCanvasBuf = NULL;
    mCanvasBufW = 0U;
    mCanvasBufH = 0U;
  }

  TotalPx = MultU64x64 (W, H);
  if (TotalPx > DivU64x32 ((UINTN)~0, sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL))) {
    return EFI_OUT_OF_RESOURCES;
  }

  mCanvasBuf = AllocateZeroPool (
      (UINTN)TotalPx * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (mCanvasBuf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  mCanvasBufW = W;
  mCanvasBufH = H;
  return EFI_SUCCESS;
}

STATIC VOID
MarkDirtyRect (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X0,
  IN     INT32            Y0,
  IN     INT32            X1,
  IN     INT32            Y1
  )
{
  if ((Ctx == NULL) || (X0 >= X1) || (Y0 >= Y1)) {
    return;
  }

  if (!Ctx->DirtyValid) {
    Ctx->DirtyX0 = X0;
    Ctx->DirtyY0 = Y0;
    Ctx->DirtyX1 = X1;
    Ctx->DirtyY1 = Y1;
    Ctx->DirtyValid = TRUE;
  } else {
    if (X0 < Ctx->DirtyX0) {
      Ctx->DirtyX0 = X0;
    }
    if (Y0 < Ctx->DirtyY0) {
      Ctx->DirtyY0 = Y0;
    }
    if (X1 > Ctx->DirtyX1) {
      Ctx->DirtyX1 = X1;
    }
    if (Y1 > Ctx->DirtyY1) {
      Ctx->DirtyY1 = Y1;
    }
  }
}

EFI_STATUS
PablCanvasBeginFrame (
  IN  BOOLEAN          RespectScreenLogWindow,
  OUT PABL_CANVAS_CTX *OutCtx
  )
{
  EFI_STATUS      Status;
  UINT32          RawSafeTop;
  UINT32          MaxSafeTop;
  UINT32          UsableH;
  UINT32          RefDim;
  PABL_THEME_MODE Mode;

  if (OutCtx == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (OutCtx, sizeof (*OutCtx));
  Status = PablCanvasEnsureReady ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((gBS != NULL) && (gBS->RaiseTPL != NULL)) {
    OutCtx->OldTpl = gBS->RaiseTPL (TPL_CALLBACK);
    OutCtx->TplRaised = TRUE;
  }

  OutCtx->ScreenW = mCanvasBufW;
  OutCtx->ScreenH = mCanvasBufH;
  OutCtx->SplitSerialActive =
      RespectScreenLogWindow &&
      IsScreenLogDisplayEnabled () &&
      !IsScreenLogTemporarilySuppressed ();

  if (OutCtx->SplitSerialActive && (OutCtx->ScreenH > 320U)) {
    UINT32 FbScale = (OutCtx->ScreenW >= 2560U) ? 3U : 2U;
    UINT32 MaxPosY = (OutCtx->ScreenH - 1U) / PABL_FBCON_FONT_HEIGHT;
    UINT32 BottomRow = (((MaxPosY * 2U) / 3U) / FbScale) * FbScale;
    if ((BottomRow > 0U) &&
        ((BottomRow * PABL_FBCON_FONT_HEIGHT) < OutCtx->ScreenH)) {
      OutCtx->ViewportH = BottomRow * PABL_FBCON_FONT_HEIGHT;
    } else {
      OutCtx->ViewportH = (OutCtx->ScreenH * 2U) / 3U;
    }
  } else {
    OutCtx->ViewportH = OutCtx->ScreenH;
  }

  OutCtx->HasRtcTime = PablQueryRtcLocalTime (&OutCtx->RtcHour, &OutCtx->RtcMin);
  Mode = PablResolveThemeMode (OutCtx->HasRtcTime, OutCtx->RtcHour);
  PablBuildThemePalette (Mode, &OutCtx->Theme);

  RawSafeTop = FixedPcdGet32 (PcdPablTopSafeAreaPx);
  MaxSafeTop = (OutCtx->ViewportH > 320U) ? (OutCtx->ViewportH / 4U) : 0U;
  OutCtx->SafeTopPx = (INT32)((RawSafeTop <= MaxSafeTop) ? RawSafeTop : MaxSafeTop);
  UsableH = (OutCtx->ViewportH > (UINT32)OutCtx->SafeTopPx)
                ? (OutCtx->ViewportH - (UINT32)OutCtx->SafeTopPx)
                : OutCtx->ViewportH;

  RefDim = (OutCtx->ScreenW < UsableH)
               ? OutCtx->ScreenW
               : UsableH;

  OutCtx->MarginX = (INT32)ClampU32 (OutCtx->ScreenW / 40U, 12U, 96U);
  OutCtx->MarginY = (INT32)ClampU32 (UsableH / 54U, 8U, 48U);
  OutCtx->BorderThin = (INT32)ClampU32 (RefDim / 640U, 1U, 3U);
  OutCtx->BorderStrong = OutCtx->BorderThin * 2;

  OutCtx->FontTitlePx     = ClampU32 ((RefDim * 50U) / 1080U, 20U, 96U);
  OutCtx->FontSloganPx    = ClampU32 ((RefDim * 28U) / 1080U, 14U, 54U);
  OutCtx->FontTileTitlePx = ClampU32 ((RefDim * 32U) / 1080U, 14U, 72U);
  OutCtx->FontBodyPx      = ClampU32 ((RefDim * 24U) / 1080U, 12U, 52U);
  OutCtx->FontSmallPx     = ClampU32 ((RefDim * 20U) / 1080U, 11U, 42U);

  PablCanvasResetClip (OutCtx);
  return EFI_SUCCESS;
}

EFI_STATUS
PablCanvasEndFrame (
  IN OUT PABL_CANVAS_CTX *Ctx
  )
{
  EFI_STATUS                    Status = EFI_SUCCESS;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;

  if (Ctx == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Gop = PablGetGraphicsOutput ();
  if ((Gop != NULL) && (mCanvasBuf != NULL) && Ctx->DirtyValid) {
    INT32 X0 = ClampI32 (Ctx->DirtyX0, 0, (INT32)mCanvasBufW);
    INT32 Y0 = ClampI32 (Ctx->DirtyY0, 0, (INT32)mCanvasBufH);
    INT32 X1 = ClampI32 (Ctx->DirtyX1, 0, (INT32)mCanvasBufW);
    INT32 Y1 = ClampI32 (Ctx->DirtyY1, 0, (INT32)mCanvasBufH);

    if ((X1 > X0) && (Y1 > Y0)) {
      Status = Gop->Blt (
          Gop,
          mCanvasBuf,
          EfiBltBufferToVideo,
          (UINTN)X0,
          (UINTN)Y0,
          (UINTN)X0,
          (UINTN)Y0,
          (UINTN)(X1 - X0),
          (UINTN)(Y1 - Y0),
          (UINTN)mCanvasBufW * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
    }
    Ctx->DirtyValid = FALSE;
  }

  if (Ctx->TplRaised && (gBS != NULL) && (gBS->RestoreTPL != NULL)) {
    gBS->RestoreTPL (Ctx->OldTpl);
    Ctx->TplRaised = FALSE;
  }

  return Status;
}

VOID
PablCanvasSetClip (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X,
  IN     INT32            Y,
  IN     INT32            W,
  IN     INT32            H
  )
{
  if (Ctx == NULL) {
    return;
  }
  if ((W <= 0) || (H <= 0)) {
    Ctx->ClipX0 = 0;
    Ctx->ClipY0 = 0;
    Ctx->ClipX1 = 0;
    Ctx->ClipY1 = 0;
    return;
  }

  Ctx->ClipX0 = ClampI32 (X, 0, (INT32)Ctx->ScreenW);
  Ctx->ClipY0 = ClampI32 (Y, 0, (INT32)Ctx->ViewportH);
  Ctx->ClipX1 = ClampI32 (X + W, 0, (INT32)Ctx->ScreenW);
  Ctx->ClipY1 = ClampI32 (Y + H, 0, (INT32)Ctx->ViewportH);
}

VOID
PablCanvasResetClip (
  IN OUT PABL_CANVAS_CTX *Ctx
  )
{
  if (Ctx == NULL) {
    return;
  }
  Ctx->ClipX0 = 0;
  Ctx->ClipY0 = 0;
  Ctx->ClipX1 = (INT32)Ctx->ScreenW;
  Ctx->ClipY1 = (INT32)Ctx->ViewportH;
}

VOID
PablCanvasFillRect (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          W,
  IN     INT32                          H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INT32 X0;
  INT32 Y0;
  INT32 X1;
  INT32 Y1;
  INT32 py;
  INT32 px;

  if ((Ctx == NULL) || (mCanvasBuf == NULL) || (W <= 0) || (H <= 0)) {
    return;
  }

  X0 = (X > Ctx->ClipX0) ? X : Ctx->ClipX0;
  Y0 = (Y > Ctx->ClipY0) ? Y : Ctx->ClipY0;
  X1 = ((X + W) < Ctx->ClipX1) ? (X + W) : Ctx->ClipX1;
  Y1 = ((Y + H) < Ctx->ClipY1) ? (Y + H) : Ctx->ClipY1;

  if ((X0 >= X1) || (Y0 >= Y1)) {
    return;
  }

  for (py = Y0; py < Y1; py++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Row =
        mCanvasBuf + ((UINTN)py * (UINTN)mCanvasBufW);
    for (px = X0; px < X1; px++) {
      Row[px] = Color;
    }
  }

  MarkDirtyRect (Ctx, X0, Y0, X1, Y1);
}

VOID
PablCanvasStrokeRect (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          W,
  IN     INT32                          H,
  IN     INT32                          Thickness,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INT32 T = Thickness;

  if ((Ctx == NULL) || (W <= 0) || (H <= 0) || (T <= 0)) {
    return;
  }
  if ((T * 2 >= W) || (T * 2 >= H)) {
    PablCanvasFillRect (Ctx, X, Y, W, H, Color);
    return;
  }

  PablCanvasFillRect (Ctx, X, Y, W, T, Color);
  PablCanvasFillRect (Ctx, X, Y + H - T, W, T, Color);
  PablCanvasFillRect (Ctx, X, Y + T, T, H - (T * 2), Color);
  PablCanvasFillRect (Ctx, X + W - T, Y + T, T, H - (T * 2), Color);
}

VOID
PablCanvasDrawBox (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          W,
  IN     INT32                          H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  FillColor,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BorderColor,
  IN     INT32                          BorderThickness
  )
{
  PablCanvasFillRect (Ctx, X, Y, W, H, FillColor);
  if (BorderThickness > 0) {
    PablCanvasStrokeRect (Ctx, X, Y, W, H, BorderThickness, BorderColor);
  }
}

VOID
PablCanvasFillPageBackground (
  IN OUT PABL_CANVAS_CTX *Ctx
  )
{
  if (Ctx == NULL) {
    return;
  }
  PablCanvasResetClip (Ctx);
  PablCanvasFillRect (Ctx, 0, 0, (INT32)Ctx->ScreenW, (INT32)Ctx->ViewportH,
                      Ctx->Theme.PageBg);
  if (Ctx->SplitSerialActive) {
    PablCanvasFillRect (
        Ctx,
        0,
        (INT32)Ctx->ViewportH - Ctx->BorderStrong,
        (INT32)Ctx->ScreenW,
        Ctx->BorderStrong,
        Ctx->Theme.BorderStrong);
  }
}

VOID
PablCanvasDrawBrandLogo (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          Size,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BorderColor,
  IN     INT32                          BorderThickness
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BlackPx = PablRgb (0x00, 0x00, 0x00);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL GreenPx = PablRgb (0x00, 0xFF, 0x00);
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL WhitePx = PablRgb (0xFF, 0xFF, 0xFF);
  INT32                         InnerX;
  INT32                         InnerY;
  INT32                         InnerSz;
  UINTN                         i;

  if ((Ctx == NULL) || (Size <= 4)) {
    return;
  }

  PablCanvasFillRect (Ctx, X, Y, Size, Size, BlackPx);

  InnerX = X + BorderThickness;
  InnerY = Y + BorderThickness;
  InnerSz = Size - (BorderThickness * 2);
  if (InnerSz > 4) {
    for (i = 0U; i < ARRAY_SIZE (mPablLogoRects); i++) {
      CONST PABL_LOGO_RECT *R = &mPablLogoRects[i];
      INT32 Rx0 = InnerX + (((INT32)R->X * InnerSz + 272) / (INT32)PABL_LOGO_VIEWBOX_DIM);
      INT32 Ry0 = InnerY + (((INT32)R->Y * InnerSz + 272) / (INT32)PABL_LOGO_VIEWBOX_DIM);
      INT32 Rx1 = InnerX + (((INT32)(R->X + R->W) * InnerSz + 272) / (INT32)PABL_LOGO_VIEWBOX_DIM);
      INT32 Ry1 = InnerY + (((INT32)(R->Y + R->H) * InnerSz + 272) / (INT32)PABL_LOGO_VIEWBOX_DIM);
      INT32 Rw = (Rx1 > Rx0) ? (Rx1 - Rx0) : 1;
      INT32 Rh = (Ry1 > Ry0) ? (Ry1 - Ry0) : 1;
      PablCanvasFillRect (Ctx, Rx0, Ry0, Rw, Rh,
                          (R->ColorId == 1U) ? GreenPx : WhitePx);
    }
  }

  if (BorderThickness > 0) {
    PablCanvasStrokeRect (Ctx, X, Y, Size, Size, BorderThickness, BorderColor);
  }
}

VOID
PablCanvasDrawTileIcon (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          Size,
  IN     PABL_TILE_ICON                 Icon,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INT32 S;
  INT32 i;

  if ((Ctx == NULL) || (Size < 12)) {
    return;
  }

  S = (Size / 10 > 2) ? (Size / 10) : 2;

  switch (Icon) {
  case PABL_ICON_PLAY:
    /* Right-pointing solid triangle */
    for (i = 0; i < (Size * 3) / 4; i++) {
      INT32 HalfH = ((Size * 3 / 4 - i) * 2) / 3;
      if (HalfH < 1) {
        HalfH = 1;
      }
      PablCanvasFillRect (Ctx, X + (Size / 6) + i,
                          Y + (Size / 2) - HalfH,
                          1, HalfH * 2, Color);
    }
    break;

  case PABL_ICON_REBOOT:
    /* Square loop arrows */
    PablCanvasStrokeRect (Ctx, X + S, Y + S, Size - S * 2, Size - S * 2, S, Color);
    PablCanvasFillRect (Ctx, X + Size - S * 4, Y, S * 3, S * 3, Color);
    break;

  case PABL_ICON_SHIELD:
    /* Padlock silhouette */
    PablCanvasStrokeRect (Ctx, X + Size / 4, Y + S, Size / 2, Size / 2, S, Color);
    PablCanvasFillRect (Ctx, X + S, Y + Size / 2 - S, Size - S * 2,
                        Size / 2, Color);
    break;

  case PABL_ICON_INFO:
    /* Framed [i] badge */
    PablCanvasStrokeRect (Ctx, X, Y, Size, Size, S, Color);
    PablCanvasFillRect (Ctx, X + (Size - S * 2) / 2, Y + S * 2, S * 2, S * 2, Color);
    PablCanvasFillRect (Ctx, X + (Size - S * 2) / 2, Y + S * 5, S * 2,
                        Size - S * 7, Color);
    break;

  case PABL_ICON_SETTINGS:
    /* Three horizontal slider tracks + knobs */
    for (i = 0; i < 3; i++) {
      INT32 BarY = Y + S * 2 + i * ((Size - S * 4) / 2);
      INT32 KnobX = X + ((i == 1) ? (Size * 3 / 5) : (Size / 4));
      PablCanvasFillRect (Ctx, X + S, BarY, Size - S * 2, S, Color);
      PablCanvasFillRect (Ctx, KnobX, BarY - S, S * 2, S * 3, Color);
    }
    break;

  case PABL_ICON_LANG:
    /* Split dual-pane translation tile */
    PablCanvasStrokeRect (Ctx, X, Y, Size, Size, S, Color);
    PablCanvasFillRect (Ctx, X + Size / 2 - (S / 2), Y + S, S, Size - S * 2, Color);
    PablCanvasFillRect (Ctx, X + S * 2, Y + Size / 3, Size / 4, S, Color);
    PablCanvasFillRect (Ctx, X + Size / 2 + S, Y + (Size * 2) / 3 - S, Size / 4, S, Color);
    break;

  case PABL_ICON_DOC:
    /* Document outline with lines */
    PablCanvasStrokeRect (Ctx, X + S, Y, Size - S * 2, Size, S, Color);
    PablCanvasFillRect (Ctx, X + S * 3, Y + S * 3, Size - S * 6, S, Color);
    PablCanvasFillRect (Ctx, X + S * 3, Y + S * 5, Size - S * 6, S, Color);
    PablCanvasFillRect (Ctx, X + S * 3, Y + S * 7, (Size - S * 6) * 2 / 3, S, Color);
    break;

  case PABL_ICON_THEME:
    /* Half-filled contrast square (Light / Dark) */
    PablCanvasStrokeRect (Ctx, X, Y, Size, Size, S, Color);
    PablCanvasFillRect (Ctx, X + Size / 2, Y, Size - Size / 2, Size, Color);
    break;

  case PABL_ICON_BACK:
    /* Left arrow */
    PablCanvasFillRect (Ctx, X + S * 2, Y + Size / 2 - (S / 2), Size - S * 3, S, Color);
    for (i = 0; i < Size / 3; i++) {
      PablCanvasFillRect (Ctx, X + S + i, Y + Size / 2 - i - (S / 2), S, S, Color);
      PablCanvasFillRect (Ctx, X + S + i, Y + Size / 2 + i - (S / 2), S, S, Color);
    }
    break;

  case PABL_ICON_POWER:
    /* Power ring + top stem */
    PablCanvasStrokeRect (Ctx, X + S, Y + S * 2, Size - S * 2, Size - S * 3, S, Color);
    PablCanvasFillRect (Ctx, X + (Size - S * 2) / 2, Y, S * 2, Size / 2, Color);
    break;

  case PABL_ICON_CHIP:
  case PABL_ICON_WARN:
  default:
    PablCanvasStrokeRect (Ctx, X + S, Y + S, Size - S * 2, Size - S * 2, S, Color);
    PablCanvasFillRect (Ctx, X + Size / 3, Y + Size / 3, Size / 3, Size / 3, Color);
    break;
  }
}

UINT32
PablCanvasLineHeight (
  IN UINT32 TargetEmPx
  )
{
  UINT32 H = (PABL_AA_LINE_HEIGHT * TargetEmPx + (PABL_AA_EM_SIZE / 2U)) /
             PABL_AA_EM_SIZE;
  return (H > 0U) ? H : 1U;
}

STATIC UINT32
SampleAaAlpha4To8 (
  IN CONST UINT8 *AlphaData,
  IN UINT32       RowBytes,
  IN UINT32       BoxW,
  IN UINT32       BoxH,
  IN INT32        Sx,
  IN INT32        Sy
  )
{
  UINT8 ByteVal;
  UINT8 Nibble;

  if ((Sx < 0) || (Sy < 0) ||
      (Sx >= (INT32)BoxW) || (Sy >= (INT32)BoxH)) {
    return 0U;
  }

  ByteVal = AlphaData[(UINT32)Sy * RowBytes + ((UINT32)Sx >> 1U)];
  Nibble = (((UINT32)Sx & 1U) == 0U)
               ? (UINT8)(ByteVal >> 4U)
               : (UINT8)(ByteVal & 0x0FU);
  return (UINT32)Nibble * 17U;
}

STATIC VOID
BlendCanvasPixel (
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Dst,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg,
  IN     UINT32                         Alpha
  )
{
  UINT32 Inv;

  if (Alpha == 0U) {
    return;
  }
  if (Alpha >= 255U) {
    *Dst = Fg;
    return;
  }

  Inv = 255U - Alpha;
  Dst->Blue     = (UINT8)((((UINT32)Fg.Blue  * Alpha) + ((UINT32)Dst->Blue  * Inv) + 127U) / 255U);
  Dst->Green    = (UINT8)((((UINT32)Fg.Green * Alpha) + ((UINT32)Dst->Green * Inv) + 127U) / 255U);
  Dst->Red      = (UINT8)((((UINT32)Fg.Red   * Alpha) + ((UINT32)Dst->Red   * Inv) + 127U) / 255U);
  Dst->Reserved = 0x00U;
}

STATIC UINT32
GlyphScaledAdvance (
  IN UINT32  CodePoint,
  IN UINT32  TargetEmPx,
  IN BOOLEAN Bold
  )
{
  CONST PABL_AA_GLYPH *G = PablAaLookupGlyph (CodePoint, Bold, NULL);
  UINT32               BaseAdv;

  if (G != NULL) {
    BaseAdv = (UINT32)G->Advance;
  } else {
    BaseAdv = (CodePoint < 0x80U) ? 22U : PABL_AA_EM_SIZE;
  }

  return (BaseAdv * TargetEmPx + (PABL_AA_EM_SIZE / 2U)) / PABL_AA_EM_SIZE;
}

STATIC UINT32
DrawSingleAaGlyph (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          CurX,
  IN     INT32                          LineTopY,
  IN     UINT32                         CodePoint,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  CONST UINT8         *AlphaData = NULL;
  CONST PABL_AA_GLYPH *G = PablAaLookupGlyph (CodePoint, Bold, &AlphaData);
  UINT32               AdvPx;
  UINT32               BoxW;
  UINT32               BoxH;
  UINT32               RowBytes;
  INT32                DstX0;
  INT32                DstY0;
  UINT32               DstW;
  UINT32               DstH;
  INT32                VisX0;
  INT32                VisY0;
  INT32                VisX1;
  INT32                VisY1;
  INT32                px;
  INT32                py;

  if (G == NULL) {
    UINT32 FallbackAdv = ((CodePoint < 0x80U ? 22U : PABL_AA_EM_SIZE) *
                          TargetEmPx + 18U) / PABL_AA_EM_SIZE;
    INT32 BoxSz = (INT32)((TargetEmPx * 2U) / 3U);
    if ((CodePoint != 0x20U) && (BoxSz >= 4)) {
      PablCanvasStrokeRect (Ctx, CurX + 2, LineTopY + 4,
                            (INT32)FallbackAdv - 4, BoxSz, 1, Color);
    }
    return FallbackAdv;
  }

  AdvPx = ((UINT32)G->Advance * TargetEmPx + (PABL_AA_EM_SIZE / 2U)) /
          PABL_AA_EM_SIZE;
  BoxW = (UINT32)G->BoxW;
  BoxH = (UINT32)G->BoxH;
  if ((BoxW == 0U) || (BoxH == 0U) || (AlphaData == NULL)) {
    return AdvPx;
  }

  DstX0 = CurX + (((INT32)G->BoxX * (INT32)TargetEmPx) / (INT32)PABL_AA_EM_SIZE);
  DstY0 = LineTopY + (((INT32)G->BoxY * (INT32)TargetEmPx) / (INT32)PABL_AA_EM_SIZE);
  DstW = (BoxW * TargetEmPx + (PABL_AA_EM_SIZE / 2U)) / PABL_AA_EM_SIZE;
  if (DstW == 0U) {
    DstW = 1U;
  }
  DstH = (BoxH * TargetEmPx + (PABL_AA_EM_SIZE / 2U)) / PABL_AA_EM_SIZE;
  if (DstH == 0U) {
    DstH = 1U;
  }

  VisX0 = (DstX0 > Ctx->ClipX0) ? DstX0 : Ctx->ClipX0;
  VisY0 = (DstY0 > Ctx->ClipY0) ? DstY0 : Ctx->ClipY0;
  VisX1 = ((DstX0 + (INT32)DstW) < Ctx->ClipX1) ? (DstX0 + (INT32)DstW) : Ctx->ClipX1;
  VisY1 = ((DstY0 + (INT32)DstH) < Ctx->ClipY1) ? (DstY0 + (INT32)DstH) : Ctx->ClipY1;

  if ((VisX0 >= VisX1) || (VisY0 >= VisY1) || (mCanvasBuf == NULL)) {
    return AdvPx;
  }

  RowBytes = (BoxW + 1U) >> 1U;

  if ((DstW == BoxW) && (DstH == BoxH)) {
    for (py = VisY0; py < VisY1; py++) {
      INT32 Sy = py - DstY0;
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL *DstRow =
          mCanvasBuf + ((UINTN)py * (UINTN)mCanvasBufW);
      for (px = VisX0; px < VisX1; px++) {
        INT32 Sx = px - DstX0;
        UINT32 Alpha = SampleAaAlpha4To8 (AlphaData, RowBytes, BoxW, BoxH, Sx, Sy);
        if (Bold && (CodePoint >= 0x80U) && (Alpha > 0U)) {
          Alpha = (Alpha * 300U) >> 8U;
          if (Alpha > 255U) {
            Alpha = 255U;
          }
        }
        BlendCanvasPixel (&DstRow[px], Color, Alpha);
      }
    }
  } else {
    for (py = VisY0; py < VisY1; py++) {
      UINT32 dy = (UINT32)(py - DstY0);
      UINT32 uy256 = (((dy * 2U + 1U) * BoxH * 128U) / DstH) + 128U;
      INT32  sy0 = (INT32)(uy256 >> 8U) - 1;
      UINT32 ty = uy256 & 0xFFU;
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL *DstRow =
          mCanvasBuf + ((UINTN)py * (UINTN)mCanvasBufW);

      for (px = VisX0; px < VisX1; px++) {
        UINT32 dx = (UINT32)(px - DstX0);
        UINT32 ux256 = (((dx * 2U + 1U) * BoxW * 128U) / DstW) + 128U;
        INT32  sx0 = (INT32)(ux256 >> 8U) - 1;
        UINT32 tx = ux256 & 0xFFU;

        UINT32 s00 = SampleAaAlpha4To8 (AlphaData, RowBytes, BoxW, BoxH, sx0,     sy0);
        UINT32 s10 = SampleAaAlpha4To8 (AlphaData, RowBytes, BoxW, BoxH, sx0 + 1, sy0);
        UINT32 s01 = SampleAaAlpha4To8 (AlphaData, RowBytes, BoxW, BoxH, sx0,     sy0 + 1);
        UINT32 s11 = SampleAaAlpha4To8 (AlphaData, RowBytes, BoxW, BoxH, sx0 + 1, sy0 + 1);

        UINT32 Top = s00 * (256U - tx) + s10 * tx;
        UINT32 Bot = s01 * (256U - tx) + s11 * tx;
        UINT32 Alpha = (Top * (256U - ty) + Bot * ty + 32768U) >> 16U;

        if (Bold && (CodePoint >= 0x80U) && (Alpha > 0U)) {
          Alpha = (Alpha * 300U) >> 8U;
          if (Alpha > 255U) {
            Alpha = 255U;
          }
        }
        BlendCanvasPixel (&DstRow[px], Color, Alpha);
      }
    }
  }

  MarkDirtyRect (Ctx, VisX0, VisY0, VisX1, VisY1);
  return AdvPx;
}

UINT32
PablCanvasMeasureTextSpan (
  IN CONST CHAR8 *Str,
  IN UINTN        ByteLen,
  IN UINT32       TargetEmPx,
  IN BOOLEAN      Bold
  )
{
  UINTN  Pos = 0U;
  UINT32 TotalW = 0U;
  UINT32 Cp = 0U;

  if ((Str == NULL) || (ByteLen == 0U) || (TargetEmPx == 0U)) {
    return 0U;
  }

  while (PablDecodeUtf8Next (Str, &Pos, ByteLen, &Cp)) {
    if ((Cp == (UINT32)'\r') || (Cp == (UINT32)'\n')) {
      continue;
    }
    TotalW += GlyphScaledAdvance (Cp, TargetEmPx, Bold);
  }
  return TotalW;
}

UINT32
PablCanvasMeasureText (
  IN CONST CHAR8 *Str,
  IN UINT32       TargetEmPx,
  IN BOOLEAN      Bold
  )
{
  if (Str == NULL) {
    return 0U;
  }
  return PablCanvasMeasureTextSpan (Str, AsciiStrLen (Str), TargetEmPx, Bold);
}

UINT32
PablCanvasDrawTextSpan (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     CONST CHAR8                   *Str,
  IN     UINTN                          ByteLen,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  UINTN  Pos = 0U;
  INT32  CurX = X;
  UINT32 Cp = 0U;

  if ((Ctx == NULL) || (Str == NULL) || (ByteLen == 0U) || (TargetEmPx == 0U)) {
    return 0U;
  }

  while (PablDecodeUtf8Next (Str, &Pos, ByteLen, &Cp)) {
    if ((Cp == (UINT32)'\r') || (Cp == (UINT32)'\n')) {
      continue;
    }
    CurX += (INT32)DrawSingleAaGlyph (Ctx, CurX, Y, Cp, TargetEmPx, Bold, Color);
  }

  return (CurX > X) ? (UINT32)(CurX - X) : 0U;
}

UINT32
PablCanvasDrawText (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     CONST CHAR8                   *Str,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  if (Str == NULL) {
    return 0U;
  }
  return PablCanvasDrawTextSpan (Ctx, X, Y, Str, AsciiStrLen (Str),
                                 TargetEmPx, Bold, Color);
}

VOID
PablCanvasDrawTextEllipsis (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          MaxWidth,
  IN     CONST CHAR8                   *Str,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  UINTN  ByteLen;
  UINT32 FullW;
  UINT32 DotsW;
  UINTN  Pos = 0U;
  UINTN  FitEnd = 0U;
  UINT32 AccW = 0U;
  UINT32 Cp = 0U;

  if ((Ctx == NULL) || (Str == NULL) || (MaxWidth <= 0) || (TargetEmPx == 0U)) {
    return;
  }

  ByteLen = AsciiStrLen (Str);
  FullW = PablCanvasMeasureTextSpan (Str, ByteLen, TargetEmPx, Bold);
  if (FullW <= (UINT32)MaxWidth) {
    PablCanvasDrawTextSpan (Ctx, X, Y, Str, ByteLen, TargetEmPx, Bold, Color);
    return;
  }

  DotsW = PablCanvasMeasureTextSpan ("...", 3U, TargetEmPx, Bold);
  if (DotsW >= (UINT32)MaxWidth) {
    PablCanvasDrawTextSpan (Ctx, X, Y, ".", 1U, TargetEmPx, Bold, Color);
    return;
  }

  while (Pos < ByteLen) {
    UINTN NextPos = Pos;
    UINT32 Adv;
    if (!PablDecodeUtf8Next (Str, &NextPos, ByteLen, &Cp)) {
      break;
    }
    if ((Cp == (UINT32)'\r') || (Cp == (UINT32)'\n')) {
      Pos = NextPos;
      continue;
    }
    Adv = GlyphScaledAdvance (Cp, TargetEmPx, Bold);
    if ((AccW + Adv + DotsW) > (UINT32)MaxWidth) {
      break;
    }
    AccW += Adv;
    FitEnd = NextPos;
    Pos = NextPos;
  }

  if (FitEnd > 0U) {
    UINT32 Drawn = PablCanvasDrawTextSpan (Ctx, X, Y, Str, FitEnd,
                                           TargetEmPx, Bold, Color);
    PablCanvasDrawTextSpan (Ctx, X + (INT32)Drawn, Y, "...", 3U,
                            TargetEmPx, Bold, Color);
  } else {
    PablCanvasDrawTextSpan (Ctx, X, Y, "...", 3U, TargetEmPx, Bold, Color);
  }
}

VOID
PablCanvasDrawTextCentered (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          RectX,
  IN     INT32                          RectY,
  IN     INT32                          RectW,
  IN     INT32                          RectH,
  IN     CONST CHAR8                   *Str,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  )
{
  INT32  LineH;
  UINT32 TextW;
  INT32  DrawX;
  INT32  DrawY;

  if ((Ctx == NULL) || (Str == NULL) || (RectW <= 4) || (RectH <= 4)) {
    return;
  }

  LineH = (INT32)PablCanvasLineHeight (TargetEmPx);
  TextW = PablCanvasMeasureText (Str, TargetEmPx, Bold);
  DrawY = RectY + ((RectH - LineH) / 2);

  if ((INT32)TextW <= (RectW - 8)) {
    DrawX = RectX + ((RectW - (INT32)TextW) / 2);
    PablCanvasDrawText (Ctx, DrawX, DrawY, Str, TargetEmPx, Bold, Color);
  } else {
    PablCanvasDrawTextEllipsis (Ctx, RectX + 4, DrawY, RectW - 8,
                                Str, TargetEmPx, Bold, Color);
  }
}

STATIC BOOLEAN
IsCjkBreakable (IN UINT32 Cp)
{
  return (Cp >= 0x2E80U);
}

INT32
PablCanvasDrawTextWrapped (
  IN OUT PABL_CANVAS_CTX               *Ctx OPTIONAL,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          MaxWidth,
  IN     INT32                          MaxHeight,
  IN     CONST CHAR8                   *Str,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color,
  IN     INT32                          LineGapPx,
  IN     BOOLEAN                        MeasureOnly
  )
{
  UINTN  ByteLen;
  UINTN  Pos = 0U;
  INT32  LineH;
  INT32  CurY = Y;
  INT32  TotalH = 0;

  if ((Str == NULL) || (MaxWidth <= 8) || (TargetEmPx == 0U)) {
    return 0;
  }

  ByteLen = AsciiStrLen (Str);
  /* Trim leading blank newlines so legacy "\n\n..." strings lay out cleanly */
  while ((Pos < ByteLen) && ((Str[Pos] == '\n') || (Str[Pos] == '\r'))) {
    Pos++;
  }
  while ((ByteLen > Pos) &&
         ((Str[ByteLen - 1U] == '\n') || (Str[ByteLen - 1U] == '\r'))) {
    ByteLen--;
  }
  if (Pos >= ByteLen) {
    return 0;
  }

  LineH = (INT32)PablCanvasLineHeight (TargetEmPx);

  while (Pos < ByteLen) {
    UINTN   LineStart;
    UINTN   ScanPos;
    UINTN   BreakEnd = 0U;
    UINTN   BreakNext = 0U;
    BOOLEAN HasBreak = FALSE;
    UINT32  LineW = 0U;
    UINTN   EmitEnd;
    UINTN   NextPos;

    if ((MaxHeight > 0) && ((CurY + LineH - Y) > MaxHeight)) {
      break;
    }

    if (Str[Pos] == '\r') {
      Pos++;
      continue;
    }
    if (Str[Pos] == '\n') {
      Pos++;
      CurY += (LineH / 2) + LineGapPx;
      TotalH = CurY - Y;
      continue;
    }
    while ((Pos < ByteLen) && (Str[Pos] == ' ')) {
      Pos++;
    }
    if (Pos >= ByteLen) {
      break;
    }

    LineStart = Pos;
    ScanPos = Pos;
    EmitEnd = Pos;
    NextPos = Pos;

    while (ScanPos < ByteLen) {
      UINTN  AfterCp = ScanPos;
      UINT32 Cp = 0U;
      UINT32 Adv;

      if (!PablDecodeUtf8Next (Str, &AfterCp, ByteLen, &Cp)) {
        break;
      }
      if (Cp == (UINT32)'\r') {
        ScanPos = AfterCp;
        continue;
      }
      if (Cp == (UINT32)'\n') {
        EmitEnd = ScanPos;
        NextPos = AfterCp;
        goto EmitLine;
      }

      Adv = GlyphScaledAdvance (Cp, TargetEmPx, Bold);
      if (((INT32)(LineW + Adv) > MaxWidth) && (ScanPos > LineStart)) {
        if (HasBreak && (BreakEnd > LineStart)) {
          EmitEnd = BreakEnd;
          NextPos = BreakNext;
        } else {
          EmitEnd = ScanPos;
          NextPos = ScanPos;
        }
        goto EmitLine;
      }

      LineW += Adv;
      if (Cp == (UINT32)' ') {
        HasBreak = TRUE;
        BreakEnd = ScanPos;
        BreakNext = AfterCp;
      } else if ((Cp == (UINT32)'-') || (Cp == (UINT32)'/') ||
                 (Cp == (UINT32)',') || IsCjkBreakable (Cp)) {
        HasBreak = TRUE;
        BreakEnd = AfterCp;
        BreakNext = AfterCp;
      }

      ScanPos = AfterCp;
    }

    EmitEnd = ScanPos;
    NextPos = ScanPos;

EmitLine:
    if (!MeasureOnly && (Ctx != NULL) && (EmitEnd > LineStart)) {
      PablCanvasDrawTextSpan (Ctx, X, CurY, Str + LineStart,
                              EmitEnd - LineStart, TargetEmPx, Bold, Color);
    }
    TotalH = (CurY + LineH) - Y;
    CurY += LineH + LineGapPx;
    Pos = (NextPos > LineStart) ? NextPos : (LineStart + 1U);
  }

  return TotalH;
}

typedef struct {
  UINT32  TitleFontPx;
  UINT32  TagFontPx;
  INT32   TitleLineH;
  INT32   TagLineH;
  INT32   TitleTagGap;
  INT32   VertPad;
  INT32   TagLineGap;
  INT32   MaxTagH;
  INT32   TagBlockH;
  INT32   TextBlockH;
  INT32   LogoSize;
  INT32   HdrTop;
  INT32   HdrInnerH;
  INT32   RuleY;
  INT32   TextX;
  INT32   FullRightX;
  BOOLEAN UseWrappedTag;
  CHAR8   TagBuf[256];
  CHAR8   WrappedTagBuf[256];
} PABL_HEADER_LAYOUT;

STATIC VOID
ComputeBreedHeaderLayout (
  IN  CONST PABL_CANVAS_CTX *Ctx,
  IN  UINT8                  Lang,
  OUT PABL_HEADER_LAYOUT    *Layout
  )
{
  CONST CHAR8 *BannerModel;
  CONST CHAR8 *TagSplitSep;
  UINT32       UsableH;
  INT32        MaxLogoSize;
  UINT32       Iter;

  ZeroMem (Layout, sizeof (*Layout));
  if (Ctx == NULL) {
    return;
  }

  BannerModel = (CONST CHAR8 *)FixedPcdGetPtr (PcdSmbiosSystemModel);
  if ((BannerModel == NULL) || (BannerModel[0] == '\0')) {
    BannerModel = (CONST CHAR8 *)FixedPcdGetPtr (PcdABLProduct);
  }
  if ((BannerModel == NULL) || (BannerModel[0] == '\0')) {
    BannerModel = "Unknown";
  }

  AsciiSPrint (Layout->TagBuf, sizeof (Layout->TagBuf),
               PablStrForLang (Lang, STR_GUI_HDR_TAGLINE),
               BannerModel);

  /* Preserve semantic split at "  |  " as a line break when wrapping */
  TagSplitSep = AsciiStrStr (Layout->TagBuf, "  |  ");
  if (TagSplitSep != NULL) {
    UINTN        PrefixLen = (UINTN)(TagSplitSep - Layout->TagBuf);
    CONST CHAR8 *SuffixStr = TagSplitSep + 5U;

    if (PrefixLen >= (sizeof (Layout->WrappedTagBuf) - 2U)) {
      PrefixLen = sizeof (Layout->WrappedTagBuf) - 2U;
    }
    if (PrefixLen > 0U) {
      AsciiStrnCpyS (Layout->WrappedTagBuf, sizeof (Layout->WrappedTagBuf),
                     Layout->TagBuf, PrefixLen);
    } else {
      Layout->WrappedTagBuf[0] = '\0';
    }
    AsciiStrCatS (Layout->WrappedTagBuf, sizeof (Layout->WrappedTagBuf), "\n");
    AsciiStrCatS (Layout->WrappedTagBuf, sizeof (Layout->WrappedTagBuf), SuffixStr);
  } else {
    AsciiStrCpyS (Layout->WrappedTagBuf, sizeof (Layout->WrappedTagBuf),
                  Layout->TagBuf);
  }

  Layout->TitleFontPx = Ctx->FontTitlePx;
  Layout->TagFontPx   = Ctx->FontSloganPx;
  Layout->TitleLineH  = (INT32)PablCanvasLineHeight (Layout->TitleFontPx);
  Layout->TagLineH    = (INT32)PablCanvasLineHeight (Layout->TagFontPx);
  Layout->TitleTagGap = ClampI32 (Layout->TitleLineH / 6, 6, 16);
  Layout->VertPad     = ClampI32 (Layout->TitleLineH / 7, 5, 16);
  Layout->TagLineGap  = ClampI32 (Layout->TagLineH / 8, 2, 6);

  UsableH = (Ctx->ViewportH > (UINT32)Ctx->SafeTopPx)
                ? (Ctx->ViewportH - (UINT32)Ctx->SafeTopPx)
                : Ctx->ViewportH;
  Layout->MaxTagH = (Layout->TagLineH * 5) + (Layout->TagLineGap * 4) + 4;
  if (Layout->MaxTagH > (INT32)(UsableH / 4U)) {
    Layout->MaxTagH = (INT32)(UsableH / 4U);
  }
  if (Layout->MaxTagH < Layout->TagLineH) {
    Layout->MaxTagH = Layout->TagLineH;
  }

  Layout->FullRightX = (INT32)Ctx->ScreenW - Ctx->MarginX;
  MaxLogoSize = (INT32)Ctx->ScreenW / 5;
  if (MaxLogoSize < 48) {
    MaxLogoSize = 48;
  }

  /* Initial header height & logo sizing (converges as slogan wraps on narrow screens) */
  Layout->LogoSize = ClampI32 (
      Layout->TitleLineH + Layout->TitleTagGap + Layout->TagLineH +
      (Layout->VertPad * 2),
      48, MaxLogoSize);
  Layout->TagBlockH = Layout->TagLineH;
  Layout->TextBlockH = Layout->TitleLineH + Layout->TitleTagGap + Layout->TagBlockH;
  Layout->HdrInnerH = Layout->TextBlockH + (Layout->VertPad * 2);
  if (Layout->HdrInnerH < Layout->LogoSize) {
    Layout->HdrInnerH = Layout->LogoSize;
  }

  for (Iter = 0U; Iter < 3U; Iter++) {
    INT32   TextX = Ctx->MarginX + Layout->LogoSize + (Ctx->MarginX / 2) + 6;
    INT32   NewTagBlockH = Layout->TagLineH;
    BOOLEAN NewUseWrapped = FALSE;
    INT32   NewTextBlockH;
    INT32   NewHdrInnerH;
    INT32   NewLogoSize;

    if (Layout->FullRightX > (TextX + 40)) {
      INT32 TagAvailW = Layout->FullRightX - TextX;
      if ((INT32)PablCanvasMeasureText (Layout->TagBuf, Layout->TagFontPx, FALSE) >
          TagAvailW) {
        NewUseWrapped = TRUE;
        NewTagBlockH = PablCanvasDrawTextWrapped (
            NULL, 0, 0, TagAvailW, Layout->MaxTagH,
            Layout->WrappedTagBuf, Layout->TagFontPx, FALSE,
            Ctx->Theme.TextSecondary, Layout->TagLineGap, TRUE);
        if (NewTagBlockH < Layout->TagLineH) {
          NewTagBlockH = Layout->TagLineH;
        }
      }
    }

    NewTextBlockH = Layout->TitleLineH + Layout->TitleTagGap + NewTagBlockH;
    NewHdrInnerH = NewTextBlockH + (Layout->VertPad * 2);
    if (NewHdrInnerH < Layout->LogoSize) {
      NewHdrInnerH = Layout->LogoSize;
    }
    NewLogoSize = ClampI32 (NewHdrInnerH, 48, MaxLogoSize);

    Layout->TagBlockH = NewTagBlockH;
    Layout->UseWrappedTag = NewUseWrapped;
    Layout->TextBlockH = NewTextBlockH;
    Layout->HdrInnerH = NewHdrInnerH;
    if (NewLogoSize == Layout->LogoSize) {
      break;
    }
    Layout->LogoSize = NewLogoSize;
  }

  Layout->TextX = Ctx->MarginX + Layout->LogoSize + (Ctx->MarginX / 2) + 6;
  Layout->HdrTop = Ctx->SafeTopPx + Ctx->MarginY;
  Layout->RuleY = Layout->HdrTop + Layout->HdrInnerH + (Ctx->MarginY / 2) + 4;
}

INT32
PablCanvasMeasureBreedHeaderHeightForLang (
  IN CONST PABL_CANVAS_CTX *Ctx,
  IN UINT8                  Lang
  )
{
  PABL_HEADER_LAYOUT Layout;

  if (Ctx == NULL) {
    return 0;
  }
  ComputeBreedHeaderLayout (Ctx, Lang, &Layout);
  return Layout.RuleY + Ctx->BorderStrong + (Ctx->MarginY / 2) + 6;
}

INT32
PablCanvasMeasureBreedHeaderHeight (
  IN CONST PABL_CANVAS_CTX *Ctx
  )
{
  return PablCanvasMeasureBreedHeaderHeightForLang (Ctx, PablI18nGetLanguage ());
}

INT32
PablCanvasDrawBreedHeaderForLang (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     UINT8            Lang,
  IN     CONST CHAR8     *BreadcrumbTitle,
  IN     CONST CHAR8     *RightExtraBadge OPTIONAL,
  IN     BOOLEAN          IsDangerAccent
  )
{
  PABL_HEADER_LAYOUT            Layout;
  UINT32                        TitleFontPx;
  UINT32                        BadgeFontPx;
  INT32                         TitleLineH;
  INT32                         BadgeLineH;
  INT32                         TextBlockH;
  INT32                         TextTopY;
  INT32                         RightLimitX;
  INT32                         BadgeH;
  INT32                         BadgePadX;
  INT32                         RtcW;
  INT32                         ExtW = 0;
  CONST CHAR8                  *TitleStr;
  CHAR8                         RtcBadge[48];
  CONST CHAR8                  *ThemeName;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL RuleColor;

  if (Ctx == NULL) {
    return 0;
  }

  ComputeBreedHeaderLayout (Ctx, Lang, &Layout);

  TitleStr    = (BreadcrumbTitle != NULL) ? BreadcrumbTitle : "PABL-FB";
  TitleFontPx = Layout.TitleFontPx;
  TitleLineH  = Layout.TitleLineH;
  TextBlockH  = Layout.TextBlockH;
  BadgeFontPx = (Ctx->ScreenW >= Ctx->ScreenH)
                    ? Ctx->FontBodyPx
                    : Ctx->FontSmallPx;
  BadgeLineH  = (INT32)PablCanvasLineHeight (BadgeFontPx);

  PablCanvasDrawBrandLogo (
      Ctx,
      Ctx->MarginX,
      Layout.HdrTop + ((Layout.HdrInnerH - Layout.LogoSize) / 2),
      Layout.LogoSize,
      Ctx->Theme.BorderStrong,
      Ctx->BorderThin);

  ThemeName = (Ctx->Theme.Mode == PABL_THEME_LIGHT)
                  ? PablStrForLang (Lang, STR_GUI_THEME_LIGHT)
                  : PablStrForLang (Lang, STR_GUI_THEME_DARK);
  if (Ctx->HasRtcTime) {
    AsciiSPrint (RtcBadge, sizeof (RtcBadge),
                 PablStrForLang (Lang, STR_GUI_RTC_BADGE_FMT),
                 Ctx->RtcHour, Ctx->RtcMin, ThemeName);
  } else {
    AsciiSPrint (RtcBadge, sizeof (RtcBadge),
                 PablStrForLang (Lang, STR_GUI_NORTC_BADGE_FMT),
                 ThemeName);
  }

  BadgeH = BadgeLineH + 10;
  BadgePadX = ClampI32 ((INT32)(BadgeFontPx / 2U), 10, 18);
  RtcW = (INT32)PablCanvasMeasureText (RtcBadge, BadgeFontPx, TRUE) +
         (BadgePadX * 2);
  RightLimitX = Layout.FullRightX - RtcW - 10;
  if ((RightExtraBadge != NULL) && (RightExtraBadge[0] != '\0')) {
    ExtW = (INT32)PablCanvasMeasureText (RightExtraBadge, BadgeFontPx, TRUE) +
           (BadgePadX * 2);
    RightLimitX -= (ExtW + 10);
  }

  /* Gracefully step down title font only if long title collides with badges */
  if (RightLimitX > (Layout.TextX + 40)) {
    while ((TitleFontPx > Ctx->FontTileTitlePx) &&
           ((INT32)PablCanvasMeasureText (TitleStr, TitleFontPx, TRUE) >
            (RightLimitX - Layout.TextX))) {
      TitleFontPx -= 2U;
    }
    TitleLineH = (INT32)PablCanvasLineHeight (TitleFontPx);
    TextBlockH = TitleLineH + Layout.TitleTagGap + Layout.TagBlockH;
  }

  TextTopY = Layout.HdrTop + ((Layout.HdrInnerH - TextBlockH) / 2);
  if (TextTopY < Layout.HdrTop) {
    TextTopY = Layout.HdrTop;
  }

  /* Right-side compact Breed console badges aligned with the top title row */
  {
    INT32 RtcX = Layout.FullRightX - RtcW;
    INT32 BadgeY = TextTopY +
                   ((TitleLineH > BadgeH) ? ((TitleLineH - BadgeH) / 2) : 0);

    PablCanvasDrawBox (Ctx, RtcX, BadgeY, RtcW, BadgeH,
                       Ctx->Theme.CardHdrBg, Ctx->Theme.CardHdrBorder,
                       Ctx->BorderThin);
    PablCanvasDrawTextCentered (Ctx, RtcX, BadgeY, RtcW, BadgeH,
                                RtcBadge, BadgeFontPx, TRUE,
                                Ctx->Theme.TextPrimary);

    if ((RightExtraBadge != NULL) && (RightExtraBadge[0] != '\0')) {
      INT32 ExtX = RtcX - 10 - ExtW;
      PablCanvasDrawBox (Ctx, ExtX, BadgeY, ExtW, BadgeH,
                         Ctx->Theme.CardBg, Ctx->Theme.BorderNormal,
                         Ctx->BorderThin);
      PablCanvasDrawTextCentered (Ctx, ExtX, BadgeY, ExtW, BadgeH,
                                  RightExtraBadge, BadgeFontPx, TRUE,
                                  Ctx->Theme.SemanticInfo);
    }
  }

  if (RightLimitX > (Layout.TextX + 40)) {
    PablCanvasDrawTextEllipsis (
        Ctx,
        Layout.TextX,
        TextTopY,
        RightLimitX - Layout.TextX,
        TitleStr,
        TitleFontPx,
        TRUE,
        IsDangerAccent ? Ctx->Theme.SemanticErr : Ctx->Theme.TextPrimary);
  }
  if (Layout.FullRightX > (Layout.TextX + 40)) {
    INT32 TagY = TextTopY + TitleLineH + Layout.TitleTagGap;
    INT32 TagAvailW = Layout.FullRightX - Layout.TextX;
    if (Layout.UseWrappedTag) {
      PablCanvasDrawTextWrapped (
          Ctx,
          Layout.TextX,
          TagY,
          TagAvailW,
          Layout.MaxTagH,
          Layout.WrappedTagBuf,
          Layout.TagFontPx,
          FALSE,
          Ctx->Theme.TextSecondary,
          Layout.TagLineGap,
          FALSE);
    } else {
      PablCanvasDrawText (
          Ctx,
          Layout.TextX,
          TagY,
          Layout.TagBuf,
          Layout.TagFontPx,
          FALSE,
          Ctx->Theme.TextSecondary);
    }
  }

  RuleColor = IsDangerAccent ? Ctx->Theme.AlertDangerBorder
                             : Ctx->Theme.BorderStrong;
  PablCanvasFillRect (
      Ctx,
      Ctx->MarginX,
      Layout.RuleY,
      (INT32)Ctx->ScreenW - (Ctx->MarginX * 2),
      Ctx->BorderStrong,
      RuleColor);

  return Layout.RuleY + Ctx->BorderStrong + (Ctx->MarginY / 2) + 6;
}

INT32
PablCanvasDrawBreedHeader (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     CONST CHAR8     *BreadcrumbTitle,
  IN     CONST CHAR8     *RightExtraBadge OPTIONAL,
  IN     BOOLEAN          IsDangerAccent
  )
{
  return PablCanvasDrawBreedHeaderForLang (
      Ctx,
      PablI18nGetLanguage (),
      BreadcrumbTitle,
      RightExtraBadge,
      IsDangerAccent);
}

VOID
PablCanvasDrawBreedButton (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X,
  IN     INT32            Y,
  IN     INT32            W,
  IN     INT32            H,
  IN     CONST CHAR8     *Label,
  IN     BOOLEAN          Focused,
  IN     BOOLEAN          IsDanger,
  IN     BOOLEAN          IsDisabled
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Bg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Border;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TextCol;
  INT32                         Thick;

  if ((Ctx == NULL) || (W <= 8) || (H <= 8)) {
    return;
  }

  if (Focused) {
    if (IsDisabled) {
      Bg      = Ctx->Theme.CardHdrBg;
      Border  = Ctx->Theme.FocusBorder;
      TextCol = Ctx->Theme.TextMuted;
    } else if (IsDanger) {
      Bg      = Ctx->Theme.FocusDangerBg;
      Border  = Ctx->Theme.FocusDangerBorder;
      TextCol = Ctx->Theme.FocusText;
    } else {
      Bg      = Ctx->Theme.FocusBg;
      Border  = Ctx->Theme.FocusBorder;
      TextCol = Ctx->Theme.FocusText;
    }
    Thick = Ctx->BorderStrong;
  } else {
    Bg      = Ctx->Theme.BtnBg;
    Border  = Ctx->Theme.BtnBorder;
    TextCol = IsDisabled
                  ? Ctx->Theme.TextMuted
                  : (IsDanger ? Ctx->Theme.SemanticErr : Ctx->Theme.TextPrimary);
    Thick = Ctx->BorderThin;
  }

  PablCanvasDrawBox (Ctx, X, Y, W, H, Bg, Border, Thick);
  if (Focused && !IsDisabled) {
    INT32 AccentW = Ctx->BorderStrong * 2;
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL AccentCol =
        IsDanger ? Ctx->Theme.SemanticErr : Ctx->Theme.FocusText;
    PablCanvasFillRect (Ctx, X + Thick, Y + Thick, AccentW,
                        H - (Thick * 2), AccentCol);
  }

  {
    CONST CHAR8 *TextStr = (Label != NULL) ? Label : "";
    UINT32       BtnFontPx =
        (H >= ((INT32)PablCanvasLineHeight (Ctx->FontTileTitlePx) + 24))
            ? Ctx->FontTileTitlePx
            : Ctx->FontBodyPx;

    if ((BtnFontPx > Ctx->FontBodyPx) &&
        ((INT32)PablCanvasMeasureText (TextStr, BtnFontPx, Focused) > (W - 24))) {
      BtnFontPx = Ctx->FontBodyPx;
    }

    PablCanvasDrawTextCentered (
        Ctx,
        X + 8,
        Y,
        W - 16,
        H,
        TextStr,
        BtnFontPx,
        Focused,
        TextCol);
  }
}

VOID
PablCanvasDrawScrollIndicator (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X,
  IN     INT32            Y,
  IN     INT32            W,
  IN     INT32            H,
  IN     PABL_ARROW_DIR   Dir
  )
{
  INT32 Cx;
  INT32 Cy;
  INT32 Span;
  INT32 i;

  if ((Ctx == NULL) || (W < 10) || (H < 10)) {
    return;
  }

  PablCanvasDrawBox (Ctx, X, Y, W, H,
                     Ctx->Theme.CardHdrBg, Ctx->Theme.BorderStrong,
                     Ctx->BorderThin);

  Cx = X + (W / 2);
  Cy = Y + (H / 2);
  Span = ((W < H) ? W : H) / 4;
  if (Span < 3) {
    Span = 3;
  }

  for (i = 0; i <= Span; i++) {
    INT32 Half = Span - i;
    switch (Dir) {
    case PABL_ARROW_LEFT:
      PablCanvasFillRect (Ctx, Cx - (Span / 2) + (Span - i),
                          Cy - Half, 1, (Half * 2) + 1,
                          Ctx->Theme.TextPrimary);
      break;
    case PABL_ARROW_RIGHT:
      PablCanvasFillRect (Ctx, Cx - (Span / 2) + i,
                          Cy - Half, 1, (Half * 2) + 1,
                          Ctx->Theme.TextPrimary);
      break;
    case PABL_ARROW_UP:
      PablCanvasFillRect (Ctx, Cx - Half,
                          Cy - (Span / 2) + (Span - i), (Half * 2) + 1, 1,
                          Ctx->Theme.TextPrimary);
      break;
    case PABL_ARROW_DOWN:
    default:
      PablCanvasFillRect (Ctx, Cx - Half,
                          Cy - (Span / 2) + i, (Half * 2) + 1, 1,
                          Ctx->Theme.TextPrimary);
      break;
    }
  }
}
