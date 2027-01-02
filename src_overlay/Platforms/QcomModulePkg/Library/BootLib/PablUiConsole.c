/*
 * Copyright (c) 2026 PABL-FB Contributors. All rights reserved.
 * SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
 *
 * Console UI backend: full-screen Breed/Metro rendering + dedicated System Logs tab.
 */

#include "AutoGen.h"
#include "FastbootVersionInfo.h"
#ifndef PABL_FB_VERSION_NAME
#define PABL_FB_VERSION_NAME "v0.0.0-dev"
#endif

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DeviceInfo.h>
#include <Library/DrawUI.h>
#include <Library/FastbootMenu.h>
#include <Library/LinuxLoaderLib.h>
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/PablLogReader.h>
#include <Library/PablUiBackend.h>
#include <Library/PablUiModel.h>
#include <Library/PartitionTableUpdate.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Uefi.h>

STATIC PABL_LOG_SOURCE mLogSource = PABL_LOG_SRC_LIVE;
STATIC BOOLEAN         mLogTailMode = TRUE;
STATIC UINT32          mLogScrollTop = 0U;
STATIC UINT32          mLogMaxScrollTop = 0U;
STATIC UINT32          mLogVisibleLines = 20U;

BOOLEAN
PablUiConsoleIsLogTailMode (VOID)
{
  return mLogTailMode;
}

PABL_LOG_SOURCE
PablUiConsoleGetLogSource (VOID)
{
  return mLogSource;
}

VOID
PablUiConsoleSetLogSource (IN PABL_LOG_SOURCE Source)
{
  if (Source >= PABL_LOG_SRC_MAX) {
    return;
  }
  if ((Source == PABL_LOG_SRC_PREV) && !PablLogReaderHasPrevLog ()) {
    return;
  }
  mLogSource = Source;
  mLogTailMode = TRUE;
  mLogScrollTop = 0U;
  mLogMaxScrollTop = 0U;
}

VOID
PablUiConsoleResetLogScroll (VOID)
{
  mLogTailMode = TRUE;
  mLogScrollTop = 0U;
  mLogMaxScrollTop = 0U;
}

STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL
ResolveTileAccentColorForBg (
  IN PABL_TILE_ACCENT Accent,
  IN BOOLEAN          OnLightSurface
  )
{
  if (OnLightSurface) {
    switch (Accent) {
    case PABL_ACCENT_START:
      return PablRgb (0x00, 0x7A, 0x00);
    case PABL_ACCENT_WARN:
      return PablRgb (0xB5, 0x50, 0x00);
    case PABL_ACCENT_DANGER:
      return PablRgb (0xBB, 0x00, 0x00);
    case PABL_ACCENT_MUTED:
      return PablRgb (0x6E, 0x6E, 0x6E);
    case PABL_ACCENT_INFO:
    default:
      return PablRgb (0x0B, 0x4A, 0x8B);
    }
  }

  switch (Accent) {
  case PABL_ACCENT_START:
    return PablRgb (0x00, 0xDD, 0x44);
  case PABL_ACCENT_WARN:
    return PablRgb (0xFF, 0xB0, 0x20);
  case PABL_ACCENT_DANGER:
    return PablRgb (0xFF, 0x4D, 0x4D);
  case PABL_ACCENT_MUTED:
    return PablRgb (0x78, 0x78, 0x78);
  case PABL_ACCENT_INFO:
  default:
    return PablRgb (0x58, 0xA6, 0xFF);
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
  PablUiFormatBatteryInfo (BattMsg, sizeof (BattMsg), &BattFg, &IsLowBatt);
  PablUiUpdateBatteryCache (&gPablUiDirtyState, BattMsg, BattFg, IsLowBatt,
                            GetTimerCountms ());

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

  if (PablUiFormatLateNightTip (LateMsg, sizeof (LateMsg))) {
    INT32 BoxH = LineH + (PadY * 2);
    AsciiStrCpyS (gPablUiDirtyState.LastLateNightRawMsg,
                  sizeof (gPablUiDirtyState.LastLateNightRawMsg), LateMsg);
    gPablUiDirtyState.LastLateNightShown = TRUE;
    PablCanvasDrawBox (Ctx, Ctx->MarginX, CurY, ContentW, BoxH,
                       Ctx->Theme.CardBg, Ctx->Theme.SemanticInfo,
                       Ctx->BorderThin);
    PablCanvasDrawTextEllipsis (Ctx, Ctx->MarginX + PadX, CurY + PadY,
                                ContentW - (PadX * 2), LateMsg,
                                Ctx->FontSmallPx, FALSE,
                                Ctx->Theme.SemanticInfo);
    CurY += BoxH + 6;
  } else {
    gPablUiDirtyState.LastLateNightRawMsg[0] = '\0';
    gPablUiDirtyState.LastLateNightShown = FALSE;
  }

  return CurY;
}

STATIC VOID
ResolveMetroTileColors (
  IN  CONST PABL_THEME_PALETTE         *Theme,
  IN  CONST PABL_UI_ITEM               *Tile,
  IN  BOOLEAN                           Focused,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutBg,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutBorder,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutAccent,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutTitle,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutSub,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutIcon,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutPillBg,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutPillBorder,
  OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL    *OutPillText,
  OUT INT32                            *OutBorderThick,
  IN  INT32                             BorderThin,
  IN  INT32                             BorderStrong
  )
{
  BOOLEAN SurfaceIsLight;

  if (Focused) {
    SurfaceIsLight = (Theme->Mode == PABL_THEME_DARK);
    *OutAccent = ResolveTileAccentColorForBg (Tile->Accent, SurfaceIsLight);
    *OutBg = Theme->TileInvertBg;
    *OutBorder = Theme->TileInvertBorder;
    *OutTitle = Tile->IsStub ? Theme->TileInvertSubText : Theme->TileInvertText;
    *OutSub = Theme->TileInvertSubText;
    *OutIcon = Tile->IsStub ? Theme->TileInvertSubText : Theme->TileInvertText;
    *OutPillBg = Theme->TileInvertPillBg;
    *OutPillBorder = Theme->TileInvertPillBorder;
    *OutPillText = Tile->IsStub ? Theme->TileInvertSubText : Theme->TileInvertText;
    *OutBorderThick = BorderStrong;
  } else {
    SurfaceIsLight = (Theme->Mode == PABL_THEME_LIGHT);
    *OutAccent = ResolveTileAccentColorForBg (Tile->Accent, SurfaceIsLight);
    *OutBg = Theme->CardBg;
    *OutBorder = Tile->IsStub ? Theme->BorderSubtle : Theme->BorderNormal;
    *OutTitle = Tile->IsStub ? Theme->TextMuted : Theme->TextPrimary;
    *OutSub = Theme->TextSecondary;
    *OutIcon = Tile->IsStub ? Theme->TextMuted : *OutAccent;
    *OutPillBg = Theme->TableKeyBg;
    *OutPillBorder = Theme->BorderSubtle;
    *OutPillText = Tile->IsStub ? Theme->TextMuted : *OutAccent;
    *OutBorderThick = BorderThin;
  }
}

STATIC VOID
RenderLandscapeMetroTile (
  IN OUT PABL_CANVAS_CTX    *Ctx,
  IN     CONST PABL_UI_ITEM *Tile,
  IN     UINT32              IndexZeroBased,
  IN     BOOLEAN             Focused,
  IN     INT32               X,
  IN     INT32               Y,
  IN     INT32               W,
  IN     INT32               H
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Bg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Border;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AccentCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TitleCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SubCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL IconCol;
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

  ResolveMetroTileColors (
      &Ctx->Theme, Tile, Focused,
      &Bg, &Border, &AccentCol, &TitleCol, &SubCol, &IconCol,
      &PillBg, &PillBorder, &PillText, &Thick,
      Ctx->BorderThin, Ctx->BorderStrong);

  AccentH = Ctx->BorderStrong * 2;
  PablCanvasDrawBox (Ctx, X, Y, W, H, Bg, Border, Thick);
  PablCanvasFillRect (Ctx, X + Thick, Y + Thick, W - (Thick * 2),
                      AccentH, AccentCol);

  Pad = (W / 14 > 10) ? (W / 14) : 10;
  IconSz = (H / 5 > 20) ? (H / 5) : 20;
  if (IconSz > ((W * 38) / 100)) {
    IconSz = (W * 38) / 100;
  }

  AsciiSPrint (IdxStr, sizeof (IdxStr), "%02u", IndexZeroBased + 1U);
  PablCanvasDrawText (Ctx, X + Pad, Y + Thick + AccentH + (Pad / 2),
                      IdxStr, Ctx->FontBodyPx, TRUE, SubCol);

  PablCanvasDrawTileIcon (Ctx, X + W - Pad - IconSz,
                          Y + Thick + AccentH + (Pad / 2),
                          IconSz, Tile->Icon, IconCol);

  {
    UINT32 PillFontPx = Ctx->FontBodyPx;
    INT32  PillW = W - (Pad * 2);

    if ((Tile->Badge[0] != '\0') && (PillW > 20) &&
        ((INT32)PablCanvasMeasureText (Tile->Badge, PillFontPx, TRUE) >
         (PillW - 16))) {
      PillFontPx = Ctx->FontSmallPx;
    }
    PillH = (INT32)PablCanvasLineHeight (PillFontPx) + 18;
    if (Tile->Badge[0] != '\0') {
      INT32 PillY = Y + H - Pad - PillH;
      if ((PillW > 20) && (PillY > (Y + IconSz + Pad))) {
        PablCanvasDrawBox (Ctx, X + Pad, PillY, PillW, PillH,
                           PillBg, PillBorder, Ctx->BorderThin);
        PablCanvasDrawTextCentered (Ctx, X + Pad, PillY, PillW, PillH,
                                    Tile->Badge, PillFontPx, TRUE,
                                    PillText);
      }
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

STATIC VOID
RenderPortraitMetroTile (
  IN OUT PABL_CANVAS_CTX    *Ctx,
  IN     CONST PABL_UI_ITEM *Tile,
  IN     UINT32              IndexZeroBased,
  IN     BOOLEAN             Focused,
  IN     INT32               X,
  IN     INT32               Y,
  IN     INT32               W,
  IN     INT32               H
  )
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Bg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Border;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AccentCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TitleCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SubCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL IconCol;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PillText;
  INT32                         Thick;
  INT32                         AccentW;
  INT32                         PadX;
  INT32                         MaxIconSz;
  INT32                         IconSz;
  INT32                         IdxW;
  INT32                         IdxY;
  INT32                         IconX;
  INT32                         TitleX;
  INT32                         RightLimitX;
  UINT32                        TitleFontPx;
  INT32                         TitleLineH;
  CHAR8                         IdxStr[12];

  ResolveMetroTileColors (
      &Ctx->Theme, Tile, Focused,
      &Bg, &Border, &AccentCol, &TitleCol, &SubCol, &IconCol,
      &PillBg, &PillBorder, &PillText, &Thick,
      Ctx->BorderThin, Ctx->BorderStrong);

  AccentW = Ctx->BorderStrong * 3;
  PablCanvasDrawBox (Ctx, X, Y, W, H, Bg, Border, Thick);
  PablCanvasFillRect (Ctx, X + Thick, Y + Thick, AccentW,
                      H - (Thick * 2), AccentCol);

  PadX = (W / 32 > 14) ? (W / 32) : 14;
  MaxIconSz = (INT32)(Ctx->FontTileTitlePx * 2U) + 12;
  if (MaxIconSz > (W / 8)) {
    MaxIconSz = W / 8;
  }
  if (MaxIconSz < 24) {
    MaxIconSz = 24;
  }
  IconSz = (H * 42) / 100;
  if (IconSz > MaxIconSz) {
    IconSz = MaxIconSz;
  }
  if (IconSz > (H - 18)) {
    IconSz = H - 18;
  }
  if (IconSz < 20) {
    IconSz = 20;
  }

  AsciiSPrint (IdxStr, sizeof (IdxStr), "%02u", IndexZeroBased + 1U);
  IdxW = (INT32)PablCanvasMeasureText (IdxStr, Ctx->FontBodyPx, TRUE);
  IdxY = Y + ((H - (INT32)PablCanvasLineHeight (Ctx->FontBodyPx)) / 2);
  PablCanvasDrawText (Ctx, X + Thick + AccentW + PadX, IdxY,
                      IdxStr, Ctx->FontBodyPx, TRUE, SubCol);

  IconX = X + Thick + AccentW + PadX + IdxW + PadX;
  PablCanvasDrawTileIcon (Ctx, IconX, Y + ((H - IconSz) / 2),
                          IconSz, Tile->Icon, IconCol);

  RightLimitX = X + W - Thick - PadX;
  if (Tile->Badge[0] != '\0') {
    INT32 PillH = (INT32)PablCanvasLineHeight (Ctx->FontSmallPx) + 16;
    INT32 PillW = (INT32)PablCanvasMeasureText (Tile->Badge, Ctx->FontSmallPx, TRUE) + 28;
    INT32 MinPillW = W / 5;
    INT32 MaxPillW = (W * 38) / 100;
    INT32 PillX;
    INT32 PillY;

    if (PillH > (H - 12)) {
      PillH = H - 12;
    }
    if (PillW < MinPillW) {
      PillW = MinPillW;
    }
    if (PillW > MaxPillW) {
      PillW = MaxPillW;
    }
    PillX = RightLimitX - PillW;
    PillY = Y + ((H - PillH) / 2);
    if (PillX > (IconX + IconSz + 40)) {
      PablCanvasDrawBox (Ctx, PillX, PillY, PillW, PillH,
                         PillBg, PillBorder, Ctx->BorderThin);
      PablCanvasDrawTextCentered (Ctx, PillX, PillY, PillW, PillH,
                                  Tile->Badge, Ctx->FontSmallPx, TRUE,
                                  PillText);
      RightLimitX = PillX - PadX;
    }
  }

  TitleX = IconX + IconSz + PadX;
  TitleFontPx = Ctx->FontTileTitlePx;
  TitleLineH = (INT32)PablCanvasLineHeight (TitleFontPx);

  if (RightLimitX > (TitleX + 24)) {
    INT32  MaxTitleW = RightLimitX - TitleX;
    UINT32 SingleW = PablCanvasMeasureText (Tile->Title, TitleFontPx, TRUE);
    if (((INT32)SingleW <= MaxTitleW) || (H < ((TitleLineH * 2) + 12))) {
      PablCanvasDrawTextEllipsis (Ctx, TitleX, Y + ((H - TitleLineH) / 2),
                                  MaxTitleW, Tile->Title,
                                  TitleFontPx, TRUE, TitleCol);
    } else {
      INT32 WrapH = PablCanvasDrawTextWrapped (
          NULL, 0, 0, MaxTitleW, H - 10, Tile->Title,
          TitleFontPx, TRUE, TitleCol, 2, TRUE);
      PablCanvasDrawTextWrapped (
          Ctx, TitleX, Y + ((H - WrapH) / 2), MaxTitleW, H - 10,
          Tile->Title, TitleFontPx, TRUE, TitleCol, 2, FALSE);
    }
  }
}

STATIC EFI_STATUS
RenderMetroTilePageCanvas (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    SelectedIndex
  )
{
  EFI_STATUS                    Status;
  PABL_CANVAS_CTX               Ctx;
  CHAR8                         IdxBadge[24];
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL DescAccent;
  INT32                         ContentX;
  INT32                         ContentW;
  INT32                         HeaderBottomY;
  INT32                         CurY;
  INT32                         BottomLimitY;
  UINT32                        DescFontPx;
  INT32                         DescLineH;
  INT32                         DescPadY;
  INT32                         DescBoxH;
  INT32                         DescBoxY;
  INT32                         DescTextW;
  INT32                         DescTextH;
  INT32                         DescTextY;
  INT32                         StripTopY;
  INT32                         StripAvailH;
  UINT32                        i;

  if ((Page == NULL) || (Page->OptionCount == 0U)) {
    return EFI_INVALID_PARAMETER;
  }
  if (SelectedIndex >= Page->OptionCount) {
    SelectedIndex = 0U;
  }

  /* Full-screen viewport (no bottom 1/3 split) */
  Status = PablCanvasBeginFrame (FALSE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  gPablUiDirtyState.LastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  AsciiSPrint (IdxBadge, sizeof (IdxBadge), "%u / %u",
               SelectedIndex + 1U, Page->OptionCount);
  HeaderBottomY = PablCanvasDrawBreedHeader (
      &Ctx, PablUiGetBreadcrumbForPage (Page->PageId), IdxBadge, FALSE);
  CurY = HeaderBottomY;

  if (Page->PageId == FASTBOOT_MENU_PAGE_MAIN) {
    CurY = DrawMainMenuStatusAndAlerts (&Ctx, CurY);
  }

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY;

  DescFontPx = Ctx.FontSloganPx;
  DescLineH = (INT32)PablCanvasLineHeight (DescFontPx);
  DescPadY = (INT32)(DescFontPx / 3U);
  if (DescPadY < 10) {
    DescPadY = 10;
  }
  if (DescPadY > 20) {
    DescPadY = 20;
  }
  DescBoxH = (DescLineH * 3) + (DescPadY * 2);
  if (DescBoxH < (((BottomLimitY - HeaderBottomY) * 11) / 100)) {
    DescBoxH = ((BottomLimitY - HeaderBottomY) * 11) / 100;
  }
  if ((BottomLimitY - CurY) < (DescBoxH + 140)) {
    DescBoxH = (DescLineH * 2) + 20;
    if ((BottomLimitY - CurY) < (DescBoxH + 100)) {
      DescBoxH = DescLineH + 14;
    }
  }
  DescBoxY = BottomLimitY - DescBoxH;

  DescAccent = ResolveTileAccentColorForBg (
      Page->Tiles[SelectedIndex].Accent,
      (Ctx.Theme.Mode == PABL_THEME_LIGHT));
  PablCanvasDrawBox (&Ctx, ContentX, DescBoxY, ContentW, DescBoxH,
                     Ctx.Theme.CardBg, Ctx.Theme.BorderStrong, Ctx.BorderThin);
  PablCanvasFillRect (&Ctx, ContentX, DescBoxY, Ctx.BorderStrong * 2, DescBoxH,
                      DescAccent);
  DescTextW = ContentW - (Ctx.BorderStrong * 2) - 28;
  DescTextH = PablCanvasDrawTextWrapped (
      NULL, 0, 0, DescTextW, DescBoxH - 12,
      Page->Tiles[SelectedIndex].Desc,
      DescFontPx, FALSE, Ctx.Theme.TextPrimary, 4, TRUE);
  DescTextY = DescBoxY + ((DescBoxH - DescTextH) / 2);
  if (DescTextY < (DescBoxY + 6)) {
    DescTextY = DescBoxY + 6;
  }
  PablCanvasDrawTextWrapped (
      &Ctx,
      ContentX + (Ctx.BorderStrong * 2) + 14,
      DescTextY,
      DescTextW,
      DescBoxH - 12,
      Page->Tiles[SelectedIndex].Desc,
      DescFontPx,
      FALSE,
      Ctx.Theme.TextPrimary,
      4,
      FALSE);

  StripTopY = CurY + 4;
  StripAvailH = (DescBoxY - 10) - StripTopY;
  if (StripAvailH < 72) {
    StripAvailH = 72;
  }

  if (Ctx.ScreenW < Ctx.ScreenH) {
    UINT32 BaseMaxVis = (StripAvailH >=
                         (((INT32)PablCanvasLineHeight (Ctx.FontTileTitlePx) + 56) * 6))
                            ? 6U
                            : 5U;
    UINT32 BaseVisibleSlots = (Page->OptionCount < BaseMaxVis)
                                  ? Page->OptionCount
                                  : BaseMaxVis;
    INT32  BaseTileGapY;
    INT32  BaseTileH;
    INT32  TileGapY;
    INT32  TileH;
    INT32  MinTileH;
    INT32  MaxTileH;
    INT32  TotalStackH;
    INT32  FocusTopInStack;
    INT32  ScrollY = 0;

    if (BaseVisibleSlots == 0U) {
      BaseVisibleSlots = 1U;
    }
    BaseTileGapY = (StripAvailH / 64 > 8) ? (StripAvailH / 64) : 8;
    if (BaseTileGapY > 22) {
      BaseTileGapY = 22;
    }
    BaseTileH = (StripAvailH - ((INT32)(BaseVisibleSlots - 1U) * BaseTileGapY)) /
                (INT32)BaseVisibleSlots;
    if (BaseTileH > (StripAvailH / 3)) {
      BaseTileH = StripAvailH / 3;
    }
    TileGapY = (BaseTileGapY * 2) / 3;
    if (TileGapY < 8) {
      TileGapY = 8;
    }
    TileH = BaseTileH / 2;
    MinTileH = (INT32)PablCanvasLineHeight (Ctx.FontTileTitlePx) + 28;
    MaxTileH = StripAvailH / 6;
    if (MaxTileH < MinTileH) {
      MaxTileH = MinTileH;
    }
    if (TileH > MaxTileH) {
      TileH = MaxTileH;
    }
    if (TileH < MinTileH) {
      TileH = MinTileH;
    }

    TotalStackH = ((INT32)Page->OptionCount * TileH) +
                  (((INT32)Page->OptionCount - 1) * TileGapY);
    FocusTopInStack = (INT32)SelectedIndex * (TileH + TileGapY);

    if (TotalStackH > StripAvailH) {
      INT32 FocusCenterY = FocusTopInStack + (TileH / 2);
      ScrollY = FocusCenterY - (StripAvailH / 2);
      if (ScrollY < 0) {
        ScrollY = 0;
      }
      if (ScrollY > (TotalStackH - StripAvailH)) {
        ScrollY = TotalStackH - StripAvailH;
      }
    }

    PablCanvasSetClip (&Ctx, ContentX, StripTopY, ContentW, StripAvailH);
    for (i = 0U; i < Page->OptionCount; i++) {
      INT32 Ty = StripTopY + ((INT32)i * (TileH + TileGapY)) - ScrollY;
      if (((Ty + TileH) > StripTopY) && (Ty < (StripTopY + StripAvailH))) {
        RenderPortraitMetroTile (&Ctx, &Page->Tiles[i], i,
                                 (i == SelectedIndex),
                                 ContentX, Ty, ContentW, TileH);
      }
    }
    PablCanvasResetClip (&Ctx);

    if (TotalStackH > StripAvailH) {
      INT32 IndW = (INT32)PablCanvasLineHeight (Ctx.FontSmallPx) + 18;
      INT32 IndH = (INT32)PablCanvasLineHeight (Ctx.FontSmallPx) + 6;
      INT32 IndX = ContentX + ContentW - IndW;

      if (ScrollY > 0) {
        PablCanvasDrawScrollIndicator (&Ctx, IndX, StripTopY, IndW, IndH,
                                       PABL_ARROW_UP);
      }
      if (ScrollY < (TotalStackH - StripAvailH)) {
        PablCanvasDrawScrollIndicator (&Ctx, IndX,
                                       StripTopY + StripAvailH - IndH,
                                       IndW, IndH, PABL_ARROW_DOWN);
      }
    }
  } else {
    UINT32 Cols = (Page->OptionCount == 4U) ? 4U : 5U;
    INT32  TileGapX = (ContentW / 68 > 10) ? (ContentW / 68) : 10;
    INT32  TileW = (ContentW - ((INT32)(Cols - 1U) * TileGapX)) / (INT32)Cols;
    INT32  HeaderToDescH = DescBoxY - HeaderBottomY;
    INT32  TileH;
    INT32  TotalStripW;
    INT32  FocusLeftInStrip;
    INT32  ScrollX = 0;
    INT32  StartX = ContentX;
    INT32  Ty;

    if (TileW < 110) {
      TileW = 110;
    }

    TileH = (HeaderToDescH * 85) / 100;
    if (TileH > (StripAvailH - 8)) {
      TileH = StripAvailH - 8;
    }
    if (TileH < 72) {
      TileH = (StripAvailH > 72) ? 72 : StripAvailH;
    }

    TotalStripW = ((INT32)Page->OptionCount * TileW) +
                  (((INT32)Page->OptionCount - 1) * TileGapX);
    FocusLeftInStrip = (INT32)SelectedIndex * (TileW + TileGapX);

    if (TotalStripW <= ContentW) {
      StartX = ContentX + ((ContentW - TotalStripW) / 2);
      ScrollX = 0;
    } else {
      INT32 FocusCenterX = FocusLeftInStrip + (TileW / 2);
      ScrollX = FocusCenterX - (ContentW / 2);
      if (ScrollX < 0) {
        ScrollX = 0;
      }
      if (ScrollX > (TotalStripW - ContentW)) {
        ScrollX = TotalStripW - ContentW;
      }
    }

    Ty = StripTopY + ((StripAvailH - TileH) / 2);
    PablCanvasSetClip (&Ctx, ContentX, StripTopY, ContentW, StripAvailH);
    for (i = 0U; i < Page->OptionCount; i++) {
      INT32 Tx = StartX + ((INT32)i * (TileW + TileGapX)) - ScrollX;
      if (((Tx + TileW) > ContentX) && (Tx < (ContentX + ContentW))) {
        RenderLandscapeMetroTile (&Ctx, &Page->Tiles[i], i,
                                  (i == SelectedIndex),
                                  Tx, Ty, TileW, TileH);
      }
    }
    PablCanvasResetClip (&Ctx);

    if (TotalStripW > ContentW) {
      INT32 IndW = (INT32)PablCanvasLineHeight (Ctx.FontSmallPx) + 8;
      INT32 IndH = (INT32)PablCanvasLineHeight (Ctx.FontBodyPx) + 14;
      INT32 IndY = StripTopY + ((StripAvailH - IndH) / 2);

      if (ScrollX > 0) {
        PablCanvasDrawScrollIndicator (&Ctx, ContentX, IndY, IndW, IndH,
                                       PABL_ARROW_LEFT);
      }
      if (ScrollX < (TotalStripW - ContentW)) {
        PablCanvasDrawScrollIndicator (&Ctx, ContentX + ContentW - IndW,
                                       IndY, IndW, IndH, PABL_ARROW_RIGHT);
      }
    }
  }

  return PablCanvasEndFrame (&Ctx);
}

STATIC INT32
MeasureAlignedDeviceInfoLayout (
  IN  CONST PABL_CANVAS_CTX  *Ctx,
  IN  INT32                   ListW,
  IN  CONST PABL_DEVINFO_ROW *Rows,
  IN  UINT32                  RowCount,
  IN  UINT32                  FontPx,
  IN  INT32                   RowGap,
  OUT INT32                  *OutKeyFieldW,
  OUT INT32                  *OutSepXOffset,
  OUT INT32                  *OutValXOffset,
  OUT INT32                  *OutValAvailW,
  OUT INT32                  *OutRowHeights
  )
{
  INT32  LineH = (INT32)PablCanvasLineHeight (FontPx);
  INT32  MaxAllowedKeyW = (Ctx->ScreenW >= Ctx->ScreenH)
                              ? ((ListW * 35) / 100)
                              : ((ListW * 44) / 100);
  INT32  KeyFieldW = 0;
  INT32  SepLeftGap;
  INT32  SepRightGap;
  INT32  ColonW;
  INT32  SepXOffset;
  INT32  ValXOffset;
  INT32  ValAvailW;
  INT32  TotalH = 0;
  UINT32 i;

  for (i = 0U; i < RowCount; i++) {
    INT32 Kw = (INT32)PablCanvasMeasureText (Rows[i].Key, FontPx, TRUE);
    if (Kw > KeyFieldW) {
      KeyFieldW = Kw;
    }
  }
  if (KeyFieldW > MaxAllowedKeyW) {
    KeyFieldW = MaxAllowedKeyW;
  }

  SepLeftGap = (INT32)(FontPx / 3U);
  if (SepLeftGap < 6) {
    SepLeftGap = 6;
  }
  if (SepLeftGap > 16) {
    SepLeftGap = 16;
  }

  SepRightGap = (INT32)(FontPx / 2U);
  if (SepRightGap < 10) {
    SepRightGap = 10;
  }
  if (SepRightGap > 24) {
    SepRightGap = 24;
  }

  ColonW = (INT32)PablCanvasMeasureText (":", FontPx, TRUE);
  SepXOffset = KeyFieldW + SepLeftGap;
  ValXOffset = SepXOffset + ColonW + SepRightGap;
  ValAvailW = ListW - ValXOffset;
  if (ValAvailW < 40) {
    ValAvailW = 40;
  }

  for (i = 0U; i < RowCount; i++) {
    BOOLEAN ValBold = (Rows[i].LegacyColor != BGR_WHITE);
    UINT32  SingleW = PablCanvasMeasureText (Rows[i].Value, FontPx, ValBold);
    INT32   Rh = LineH;

    if ((INT32)SingleW > ValAvailW) {
      INT32 MaxWrapH = (LineH * 2) + 4;
      INT32 WrapH = PablCanvasDrawTextWrapped (
          NULL, 0, 0, ValAvailW, MaxWrapH,
          Rows[i].Value, FontPx, ValBold, PablRgb (0, 0, 0), 2, TRUE);
      if (WrapH > Rh) {
        Rh = WrapH;
      }
    }
    if (OutRowHeights != NULL) {
      OutRowHeights[i] = Rh;
    }
    TotalH += Rh;
    if ((i + 1U) < RowCount) {
      TotalH += RowGap;
    }
  }

  if (OutKeyFieldW != NULL) {
    *OutKeyFieldW = KeyFieldW;
  }
  if (OutSepXOffset != NULL) {
    *OutSepXOffset = SepXOffset;
  }
  if (OutValXOffset != NULL) {
    *OutValXOffset = ValXOffset;
  }
  if (OutValAvailW != NULL) {
    *OutValAvailW = ValAvailW;
  }
  return TotalH;
}

STATIC VOID
DrawAlignedDeviceInfoList (
  IN OUT PABL_CANVAS_CTX        *Ctx,
  IN     INT32                   AreaX,
  IN     INT32                   AreaY,
  IN     INT32                   AreaW,
  IN     INT32                   AreaH,
  IN     CONST PABL_DEVINFO_ROW *Rows,
  IN     UINT32                  RowCount
  )
{
  UINT32 Candidates[3];
  UINT32 FontPx;
  INT32  PadX;
  INT32  PadY;
  INT32  ListX;
  INT32  ListW;
  INT32  ListAvailH;
  INT32  LineH;
  INT32  RowGap;
  INT32  KeyFieldW = 0;
  INT32  SepXOffset = 0;
  INT32  ValXOffset = 0;
  INT32  ValAvailW = 0;
  INT32  RowHeights[PABL_MAX_DEVINFO_ROWS];
  INT32  TotalH = 0;
  INT32  CurY;
  UINT32 c;
  UINT32 i;

  if ((Ctx == NULL) || (Rows == NULL) || (RowCount == 0U) ||
      (RowCount > PABL_MAX_DEVINFO_ROWS) || (AreaW <= 60) || (AreaH <= 40)) {
    return;
  }

  PadX = (AreaW / 80 > 8) ? (AreaW / 80) : 8;
  if (PadX > 24) {
    PadX = 24;
  }
  PadY = (AreaH / 64 > 6) ? (AreaH / 64) : 6;
  if (PadY > 20) {
    PadY = 20;
  }

  ListX = AreaX + PadX;
  ListW = AreaW - (PadX * 2);
  ListAvailH = AreaH - (PadY * 2);

  Candidates[0] = Ctx->FontSloganPx;
  Candidates[1] = Ctx->FontBodyPx;
  Candidates[2] = Ctx->FontSmallPx;
  FontPx = Ctx->FontSmallPx;
  RowGap = 8;

  for (c = 0U; c < ARRAY_SIZE (Candidates); c++) {
    UINT32 CandPx = Candidates[c];
    INT32  CandLineH = (INT32)PablCanvasLineHeight (CandPx);
    INT32  CandGap = CandLineH / 3;

    if (CandGap < 6) {
      CandGap = 6;
    }
    if (CandGap > 20) {
      CandGap = 20;
    }
    TotalH = MeasureAlignedDeviceInfoLayout (
        Ctx, ListW, Rows, RowCount, CandPx, CandGap,
        &KeyFieldW, &SepXOffset, &ValXOffset, &ValAvailW, RowHeights);
    FontPx = CandPx;
    RowGap = CandGap;
    if (TotalH <= ListAvailH) {
      break;
    }
  }

  while ((TotalH > ListAvailH) && (FontPx > 12U)) {
    FontPx -= 2U;
    RowGap = (INT32)PablCanvasLineHeight (FontPx) / 4;
    if (RowGap < 4) {
      RowGap = 4;
    }
    TotalH = MeasureAlignedDeviceInfoLayout (
        Ctx, ListW, Rows, RowCount, FontPx, RowGap,
        &KeyFieldW, &SepXOffset, &ValXOffset, &ValAvailW, RowHeights);
  }

  LineH = (INT32)PablCanvasLineHeight (FontPx);
  if ((TotalH < ListAvailH) && (RowCount > 1U)) {
    INT32 MaxComfortGap = (LineH * 2) / 3;
    INT32 ExtraPerGap = (ListAvailH - TotalH) / (INT32)(RowCount - 1U);
    INT32 NewGap = RowGap + ExtraPerGap;
    if (NewGap > MaxComfortGap) {
      NewGap = MaxComfortGap;
    }
    if (NewGap > RowGap) {
      RowGap = NewGap;
      TotalH = MeasureAlignedDeviceInfoLayout (
          Ctx, ListW, Rows, RowCount, FontPx, RowGap,
          &KeyFieldW, &SepXOffset, &ValXOffset, &ValAvailW, RowHeights);
    }
  }

  CurY = AreaY + PadY;
  PablCanvasSetClip (Ctx, AreaX, AreaY, AreaW, AreaH);
  for (i = 0U; i < RowCount; i++) {
    INT32                         Rh = RowHeights[i];
    BOOLEAN                       ValBold = (Rows[i].LegacyColor != BGR_WHITE);
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL ValCol =
        PablCanvasMapSemanticColor (&Ctx->Theme, Rows[i].LegacyColor);

    if ((CurY + LineH) > (AreaY + AreaH)) {
      break;
    }

    PablCanvasDrawTextEllipsis (
        Ctx, ListX, CurY, KeyFieldW,
        Rows[i].Key, FontPx, TRUE, Ctx->Theme.TextSecondary);
    PablCanvasDrawText (
        Ctx, ListX + SepXOffset, CurY,
        ":", FontPx, TRUE, Ctx->Theme.TextMuted);

    if (Rh > LineH) {
      PablCanvasDrawTextWrapped (
          Ctx, ListX + ValXOffset, CurY, ValAvailW, Rh + 2,
          Rows[i].Value, FontPx, ValBold, ValCol, 2, FALSE);
    } else {
      PablCanvasDrawTextEllipsis (
          Ctx, ListX + ValXOffset, CurY, ValAvailW,
          Rows[i].Value, FontPx, ValBold, ValCol);
    }

    CurY += Rh + RowGap;
  }
  PablCanvasResetClip (Ctx);
}

STATIC EFI_STATUS
RenderDeviceInfoPageCanvas (IN BOOLEAN ForceSuperRefresh)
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

  PablUiCollectDeviceInfoRows (Rows, &RowCount, ForceSuperRefresh);

  Status = PablCanvasBeginFrame (FALSE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  gPablUiDirtyState.LastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_DEVINFO),
                                    "1 / 1", FALSE);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY;

  {
    INT32 AvailH = BottomLimitY - TopY;
    BtnH = (INT32)(PablCanvasLineHeight (Ctx.FontTileTitlePx) * 2U) + 20;
    if (BtnH < ((AvailH * 8) / 100)) {
      BtnH = (AvailH * 8) / 100;
    }
    if (BtnH > (AvailH / 5)) {
      BtnH = AvailH / 5;
    }
    if (BtnH < 36) {
      BtnH = 36;
    }
  }
  BtnY = BottomLimitY - BtnH;
  BoxAvailH = (BtnY - 12) - TopY;
  if (BoxAvailH < 80) {
    BoxAvailH = 80;
  }

  if (RowCount > 0U) {
    DrawAlignedDeviceInfoList (&Ctx, ContentX, TopY, ContentW, BoxAvailH,
                               &Rows[0], RowCount);
  }

  PablCanvasDrawBreedButton (&Ctx, ContentX, BtnY, ContentW, BtnH,
                             PablStr (STR_GUI_BTN_BACK_MAIN),
                             TRUE, FALSE, FALSE);

  return PablCanvasEndFrame (&Ctx);
}

STATIC INT32
MeasureConsoleLogLineHeight (
  IN PABL_LOG_SOURCE Source,
  IN UINT32          LineIndex,
  IN INT32           MaxWidth,
  IN UINT32          FontPx,
  IN INT32           LineH,
  IN INT32           WrapLineGap
  )
{
  CHAR8          LineBuf[512];
  PABL_LOG_LEVEL Lvl = PABL_LOG_LVL_INFO;
  BOOLEAN        Bold;
  INT32          H;

  if (!PablLogReaderGetLine (Source, LineIndex, LineBuf,
                             sizeof (LineBuf), &Lvl)) {
    return LineH;
  }
  Bold = (Lvl == PABL_LOG_LVL_ERR);
  if ((INT32)PablCanvasMeasureText (LineBuf, FontPx, Bold) <= MaxWidth) {
    return LineH;
  }
  H = PablCanvasDrawTextWrapped (
      NULL, 0, 0, MaxWidth, 0,
      LineBuf, FontPx, Bold, PablRgb (0, 0, 0), WrapLineGap, TRUE);
  return (H > LineH) ? H : LineH;
}

STATIC EFI_STATUS
RenderLogsPageCanvas (VOID)
{
  EFI_STATUS      Status;
  PABL_CANVAS_CTX Ctx;
  UINT32          LineCount;
  UINT32          FontPx;
  INT32           LineH;
  INT32           EntryGap;
  INT32           WrapLineGap;
  INT32           ContentX;
  INT32           ContentW;
  INT32           TopY;
  INT32           BottomLimitY;
  INT32           HintH;
  INT32           HintY;
  INT32           LogBoxY;
  INT32           LogBoxH;
  INT32           InnerPad;
  INT32           LogTextW;
  INT32           LogAvailH;
  UINT32          TailStartLine = 0U;
  UINT32          StartLine;
  UINT32          EndLine;
  CHAR8           BadgeBuf[64];
  CHAR8           LineBuf[512];
  UINT32          i;

  PablLogReaderRefresh (mLogSource, NULL);
  LineCount = PablLogReaderGetLineCount (mLogSource);

  Status = PablCanvasBeginFrame (FALSE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  gPablUiDirtyState.LastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY;

  FontPx = Ctx.FontSmallPx;
  if (FontPx > 32U) {
    FontPx = 32U;
  }
  if (FontPx < 14U) {
    FontPx = 14U;
  }
  LineH = (INT32)PablCanvasLineHeight (FontPx);
  EntryGap = 6;
  WrapLineGap = 2;

  HintH = LineH + 26;
  HintY = BottomLimitY - HintH;

  /* Measure exact header height (including wrapped slogan) before computing log range */
  TopY = PablCanvasMeasureBreedHeaderHeight (&Ctx);

  LogBoxY = TopY;
  LogBoxH = (HintY - 8) - LogBoxY;
  if (LogBoxH < 60) {
    LogBoxH = 60;
  }
  InnerPad = 14;
  LogTextW = ContentW - (InnerPad * 2);
  LogAvailH = LogBoxH - (InnerPad * 2);
  if (LogAvailH < LineH) {
    LogAvailH = LineH;
  }

  if (LineCount == 0U) {
    StartLine = 0U;
    EndLine = 0U;
    mLogScrollTop = 0U;
    mLogMaxScrollTop = 0U;
    mLogVisibleLines = 1U;
    AsciiSPrint (BadgeBuf, sizeof (BadgeBuf), "%a | 0 / 0",
                 PablStr ((mLogSource == PABL_LOG_SRC_PREV)
                              ? STR_GUI_LOGS_PREV
                              : STR_GUI_LOGS_LIVE));
  } else {
    INT32  UsedH = 0;
    UINT32 BackIdx = LineCount;

    TailStartLine = LineCount - 1U;
    while (BackIdx > 0U) {
      INT32 H;
      INT32 Needed;
      BackIdx--;
      H = MeasureConsoleLogLineHeight (mLogSource, BackIdx, LogTextW,
                                       FontPx, LineH, WrapLineGap);
      Needed = (UsedH == 0) ? H : (EntryGap + H);
      if ((UsedH > 0) && ((UsedH + Needed) > LogAvailH)) {
        break;
      }
      UsedH += Needed;
      TailStartLine = BackIdx;
      if (UsedH >= LogAvailH) {
        break;
      }
    }
    mLogMaxScrollTop = TailStartLine;

    if (mLogTailMode || (mLogScrollTop >= TailStartLine)) {
      mLogScrollTop = TailStartLine;
      mLogTailMode = TRUE;
    }

    StartLine = mLogScrollTop;
    EndLine = StartLine;
    UsedH = 0;
    for (i = StartLine; i < LineCount; i++) {
      INT32 H = MeasureConsoleLogLineHeight (mLogSource, i, LogTextW,
                                             FontPx, LineH, WrapLineGap);
      INT32 Needed = (UsedH == 0) ? H : (EntryGap + H);
      if ((UsedH > 0) && ((UsedH + Needed) > LogAvailH)) {
        break;
      }
      UsedH += Needed;
      EndLine = i + 1U;
      if (UsedH >= LogAvailH) {
        break;
      }
    }
    if (EndLine <= StartLine) {
      EndLine = StartLine + 1U;
    }
    mLogVisibleLines = EndLine - StartLine;

    if (mLogTailMode) {
      AsciiSPrint (BadgeBuf, sizeof (BadgeBuf), "%a | %a %u-%u/%u",
                   PablStr ((mLogSource == PABL_LOG_SRC_PREV)
                                ? STR_GUI_LOGS_PREV
                                : STR_GUI_LOGS_LIVE),
                   PablStr (STR_GUI_LOGS_TAIL),
                   StartLine + 1U, EndLine, LineCount);
    } else {
      AsciiSPrint (BadgeBuf, sizeof (BadgeBuf), "%a | L %u-%u/%u",
                   PablStr ((mLogSource == PABL_LOG_SRC_PREV)
                                ? STR_GUI_LOGS_PREV
                                : STR_GUI_LOGS_LIVE),
                   StartLine + 1U, EndLine, LineCount);
    }
  }

  /* Draw header once with final exact range badge */
  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_LOGS),
                                    BadgeBuf, FALSE);
  LogBoxY = TopY;
  LogBoxH = (HintY - 8) - LogBoxY;
  if (LogBoxH < 60) {
    LogBoxH = 60;
  }
  LogAvailH = LogBoxH - (InnerPad * 2);
  if (LogAvailH < LineH) {
    LogAvailH = LineH;
  }

  /* Main log card */
  PablCanvasDrawBox (&Ctx, ContentX, LogBoxY, ContentW, LogBoxH,
                     Ctx.Theme.CardBg, Ctx.Theme.BorderStrong, Ctx.BorderThin);

  PablCanvasSetClip (&Ctx, ContentX + InnerPad, LogBoxY + InnerPad,
                     LogTextW, LogAvailH);

  if (LineCount == 0U) {
    PablCanvasDrawTextCentered (&Ctx, ContentX, LogBoxY, ContentW, LogBoxH,
                                PablStr (STR_GUI_LOGS_EMPTY),
                                Ctx.FontBodyPx, FALSE, Ctx.Theme.TextMuted);
  } else {
    INT32 CurY = LogBoxY + InnerPad;
    INT32 MaxY = LogBoxY + InnerPad + LogAvailH;
    for (i = StartLine; i < EndLine; i++) {
      PABL_LOG_LEVEL                Lvl = PABL_LOG_LVL_INFO;
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL Col = Ctx.Theme.TextPrimary;
      BOOLEAN                       Bold = FALSE;
      INT32                         RemH = MaxY - CurY;
      INT32                         DrawnH;

      if (RemH < LineH) {
        break;
      }
      if (!PablLogReaderGetLine (mLogSource, i, LineBuf, sizeof (LineBuf), &Lvl)) {
        continue;
      }

      if (Lvl == PABL_LOG_LVL_ERR) {
        Col = Ctx.Theme.SemanticErr;
        Bold = TRUE;
      } else if (Lvl == PABL_LOG_LVL_WARN) {
        Col = Ctx.Theme.SemanticWarn;
        Bold = FALSE;
      } else if (Lvl == PABL_LOG_LVL_DEBUG) {
        Col = Ctx.Theme.TextMuted;
      }

      DrawnH = PablCanvasDrawTextWrapped (
          &Ctx, ContentX + InnerPad, CurY, LogTextW, RemH,
          LineBuf, FontPx, Bold, Col, WrapLineGap, FALSE);
      if (DrawnH < LineH) {
        DrawnH = LineH;
      }
      CurY += DrawnH + EntryGap;
    }
  }

  PablCanvasResetClip (&Ctx);

  /* Right-edge scrollbar indicator when log exceeds viewport */
  if ((LineCount > 0U) && (TailStartLine > 0U)) {
    INT32 VisibleCount = (INT32)(EndLine - StartLine);
    INT32 TrackX = ContentX + ContentW - 8;
    INT32 TrackY = LogBoxY + 4;
    INT32 TrackH = LogBoxH - 8;
    INT32 ThumbH = (TrackH * VisibleCount) / (INT32)LineCount;
    INT32 ThumbY;
    if (ThumbH < 18) {
      ThumbH = 18;
    }
    if (ThumbH > TrackH) {
      ThumbH = TrackH;
    }
    ThumbY = TrackY + (((TrackH - ThumbH) * (INT32)StartLine) /
                       (INT32)TailStartLine);
    PablCanvasFillRect (&Ctx, TrackX, TrackY, 4, TrackH, Ctx.Theme.BorderSubtle);
    PablCanvasFillRect (&Ctx, TrackX, ThumbY, 4, ThumbH, Ctx.Theme.SemanticInfo);
  }

  /* Clean bottom 3-key control bar */
  PablCanvasDrawBox (&Ctx, ContentX, HintY, ContentW, HintH,
                     Ctx.Theme.TableKeyBg, Ctx.Theme.BorderNormal,
                     Ctx.BorderThin);
  PablCanvasDrawTextCentered (&Ctx, ContentX, HintY, ContentW, HintH,
                              PablStr (STR_GUI_LOGS_HINT_3KEY),
                              FontPx, TRUE, Ctx.Theme.TextSecondary);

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
    TargetsCsv = "raw_boot,raw_abl,xbl,partition:4";
  }

  Status = PablCanvasBeginFrame (FALSE, &Ctx);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  gPablUiDirtyState.LastRenderedThemeMode = Ctx.Theme.Mode;
  PablCanvasFillPageBackground (&Ctx);

  AsciiSPrint (IdxBadge, sizeof (IdxBadge), "%u / %u",
               SelectedIndex + 1U, Page->OptionCount);
  TopY = PablCanvasDrawBreedHeader (&Ctx, PablStr (STR_GUI_BC_DECLINED),
                                    IdxBadge, TRUE);

  ContentX = Ctx.MarginX;
  ContentW = (INT32)Ctx.ScreenW - (Ctx.MarginX * 2);
  BottomLimitY = (INT32)Ctx.ViewportH - Ctx.MarginY;

  {
    INT32 AvailH = BottomLimitY - TopY;
    BtnGap = (AvailH / 140 > 8) ? (AvailH / 140) : 8;
    if (BtnGap > 16) {
      BtnGap = 16;
    }
    BtnH = (INT32)(PablCanvasLineHeight (Ctx.FontBodyPx) * 2U) + 12;
    BtnStackH = ((INT32)Page->OptionCount * BtnH) +
                (((INT32)Page->OptionCount - 1) * BtnGap);
    if (BtnStackH > ((AvailH * 56) / 100)) {
      BtnH = (((AvailH * 56) / 100) -
              (((INT32)Page->OptionCount - 1) * BtnGap)) /
             (INT32)Page->OptionCount;
      if (BtnH < 24) {
        BtnH = 24;
      }
      BtnStackH = ((INT32)Page->OptionCount * BtnH) +
                  (((INT32)Page->OptionCount - 1) * BtnGap);
    }
  }

  BtnTopY = BottomLimitY - BtnStackH;
  CardH = (BtnTopY - 10) - TopY;
  if (CardH < 80) {
    CardH = 80;
  }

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
  PablUiFormatBatteryInfo (BattMsg, sizeof (BattMsg), &BattFg, &IsLowBatt);
  PablUiUpdateBatteryCache (&gPablUiDirtyState, BattMsg, BattFg, IsLowBatt,
                            GetTimerCountms ());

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
ConsoleInit (VOID)
{
  return PablCanvasEnsureReady ();
}

STATIC VOID
ConsoleDeinit (VOID)
{
}

STATIC EFI_STATUS
ConsoleRenderPage (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    SelectedIndex,
  IN BOOLEAN                   ForceSuperRefresh
  )
{
  if (Page == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  if (Page->PageId == FASTBOOT_MENU_PAGE_DEVINFO) {
    return RenderDeviceInfoPageCanvas (ForceSuperRefresh);
  }
  if (Page->PageId == FASTBOOT_MENU_PAGE_LOGS) {
    return RenderLogsPageCanvas ();
  }
  if (Page->PageId == FASTBOOT_MENU_PAGE_TERMS_DECLINED) {
    return RenderDeclinedRestorePageCanvas (Page, SelectedIndex);
  }
  return RenderMetroTilePageCanvas (Page, SelectedIndex);
}

STATIC EFI_STATUS
ConsoleOnFocusChange (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    NewIndex
  )
{
  return ConsoleRenderPage (Page, NewIndex, FALSE);
}

STATIC EFI_STATUS
ConsoleOnLogScroll (
  IN INT32   DeltaLines,
  IN BOOLEAN ToTail
  )
{
  UINT32 LineCount;
  UINT32 MaxTop;
  INT32  NewTop;

  PablLogReaderRefresh (mLogSource, NULL);
  LineCount = PablLogReaderGetLineCount (mLogSource);
  MaxTop = (mLogMaxScrollTop < LineCount)
               ? mLogMaxScrollTop
               : ((LineCount > mLogVisibleLines)
                      ? (LineCount - mLogVisibleLines)
                      : 0U);

  if (ToTail) {
    mLogScrollTop = MaxTop;
    mLogTailMode = TRUE;
  } else {
    INT32 BaseTop = mLogTailMode ? (INT32)MaxTop : (INT32)mLogScrollTop;
    INT32 Step = DeltaLines;
    INT32 MaxStep = (mLogVisibleLines > 1U)
                        ? (INT32)(mLogVisibleLines - 1U)
                        : 1;

    if (Step > MaxStep) {
      Step = MaxStep;
    } else if (Step < -MaxStep) {
      Step = -MaxStep;
    }

    NewTop = BaseTop + Step;
    if (NewTop < 0) {
      NewTop = 0;
    }
    if (NewTop >= (INT32)MaxTop) {
      mLogScrollTop = MaxTop;
      mLogTailMode = TRUE;
    } else {
      mLogScrollTop = (UINT32)NewTop;
      mLogTailMode = FALSE;
    }
  }

  return RenderLogsPageCanvas ();
}

STATIC EFI_STATUS
ConsoleOnDataDirty (
  IN CONST FASTBOOT_MENU_PAGE *Page,
  IN UINT32                    SelectedIndex
  )
{
  return ConsoleRenderPage (Page, SelectedIndex, FALSE);
}

STATIC VOID
ConsoleTick (IN UINT64 NowMs)
{
  (VOID)NowMs;
  /* Reserved for Phase 3 animations & smooth scrolling */
}

CONST PABL_UI_BACKEND gPablUiBackendConsole = {
  .ProfileId           = PABL_UI_PROFILE_CONSOLE,
  .Name                = "console",
  .SuppressFbConInMenu = TRUE,
  .SupportsAnimation   = FALSE,
  .Init                = ConsoleInit,
  .Deinit              = ConsoleDeinit,
  .RenderPage          = ConsoleRenderPage,
  .OnFocusChange       = ConsoleOnFocusChange,
  .OnLogScroll         = ConsoleOnLogScroll,
  .OnDataDirty         = ConsoleOnDataDirty,
  .Tick                = ConsoleTick,
};
