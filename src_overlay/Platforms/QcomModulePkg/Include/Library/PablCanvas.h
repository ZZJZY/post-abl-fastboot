/*
 * Copyright (c) 2026 PABL-FB Contributors. All rights reserved.
 * SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
 */

#ifndef __PABL_CANVAS_H__
#define __PABL_CANVAS_H__

#include <Uefi.h>
#include <Protocol/GraphicsOutput.h>
#include <Library/DrawUI.h>

typedef enum {
  PABL_THEME_DARK = 0,
  PABL_THEME_LIGHT = 1
} PABL_THEME_MODE;

typedef enum {
  PABL_ICON_PLAY = 0,
  PABL_ICON_REBOOT,
  PABL_ICON_SHIELD,
  PABL_ICON_INFO,
  PABL_ICON_SETTINGS,
  PABL_ICON_LANG,
  PABL_ICON_DOC,
  PABL_ICON_THEME,
  PABL_ICON_BACK,
  PABL_ICON_WARN,
  PABL_ICON_POWER,
  PABL_ICON_CHIP
} PABL_TILE_ICON;

typedef struct {
  PABL_THEME_MODE               Mode;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL PageBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardHdrBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL CardHdrBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TableKeyBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BtnBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BtnBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BorderStrong;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BorderNormal;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL BorderSubtle;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TextPrimary;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TextSecondary;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TextMuted;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusStartBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusStartBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusDangerBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusDangerBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusText;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL FocusSubText;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertText;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertSubText;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertPillBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL TileInvertPillBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SemanticOk;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SemanticWarn;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SemanticErr;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL SemanticInfo;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AlertWarnBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AlertWarnBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AlertDangerHdrBg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AlertDangerBorder;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL AlertDangerText;
} PABL_THEME_PALETTE;

typedef struct {
  UINT32                        ScreenW;
  UINT32                        ScreenH;
  UINT32                        ViewportH;
  BOOLEAN                       SplitSerialActive;
  BOOLEAN                       HasRtcTime;
  UINT32                        RtcHour;
  UINT32                        RtcMin;
  PABL_THEME_PALETTE            Theme;
  INT32                         MarginX;
  INT32                         MarginY;
  INT32                         SafeTopPx;
  INT32                         BorderThin;
  INT32                         BorderStrong;
  UINT32                        FontTitlePx;
  UINT32                        FontSloganPx;
  UINT32                        FontTileTitlePx;
  UINT32                        FontBodyPx;
  UINT32                        FontSmallPx;
  INT32                         ClipX0;
  INT32                         ClipY0;
  INT32                         ClipX1;
  INT32                         ClipY1;
  INT32                         DirtyX0;
  INT32                         DirtyY0;
  INT32                         DirtyX1;
  INT32                         DirtyY1;
  BOOLEAN                       DirtyValid;
  BOOLEAN                       TplRaised;
  EFI_TPL                       OldTpl;
} PABL_CANVAS_CTX;

STATIC inline EFI_GRAPHICS_OUTPUT_BLT_PIXEL
PablRgb (IN UINT8 R, IN UINT8 G, IN UINT8 B)
{
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL Px;
  Px.Blue = B;
  Px.Green = G;
  Px.Red = R;
  Px.Reserved = 0x00U;
  return Px;
}

BOOLEAN
PablDecodeUtf8Next (
  IN     CONST CHAR8 *Str,
  IN OUT UINTN       *BytePos,
  IN     UINTN        ByteLen,
  OUT    UINT32      *OutCp
  );

BOOLEAN
PablQueryRtcLocalTime (
  OUT UINT32 *OutHour OPTIONAL,
  OUT UINT32 *OutMin OPTIONAL
  );

PABL_THEME_MODE
PablResolveThemeMode (
  IN BOOLEAN HasRtcTime,
  IN UINT32  RtcHour
  );

VOID
PablBuildThemePalette (
  IN  PABL_THEME_MODE     Mode,
  OUT PABL_THEME_PALETTE *OutPalette
  );

EFI_GRAPHICS_OUTPUT_BLT_PIXEL
PablCanvasMapSemanticColor (
  IN CONST PABL_THEME_PALETTE *Theme,
  IN UINT32                    LegacyBgrColor
  );

EFI_STATUS
PablCanvasEnsureReady (
  VOID
  );

EFI_STATUS
PablCanvasBeginFrame (
  IN  BOOLEAN          RespectScreenLogWindow,
  OUT PABL_CANVAS_CTX *OutCtx
  );

EFI_STATUS
PablCanvasEndFrame (
  IN OUT PABL_CANVAS_CTX *Ctx
  );

VOID
PablCanvasSetClip (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X,
  IN     INT32            Y,
  IN     INT32            W,
  IN     INT32            H
  );

VOID
PablCanvasResetClip (
  IN OUT PABL_CANVAS_CTX *Ctx
  );

VOID
PablCanvasFillPageBackground (
  IN OUT PABL_CANVAS_CTX *Ctx
  );

VOID
PablCanvasFillRect (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          W,
  IN     INT32                          H,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

VOID
PablCanvasStrokeRect (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          W,
  IN     INT32                          H,
  IN     INT32                          Thickness,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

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
  );

VOID
PablCanvasDrawBrandLogo (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          Size,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  BorderColor,
  IN     INT32                          BorderThickness
  );

VOID
PablCanvasDrawTileIcon (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     INT32                          Size,
  IN     PABL_TILE_ICON                 Icon,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

UINT32
PablCanvasLineHeight (
  IN UINT32 TargetEmPx
  );

UINT32
PablCanvasMeasureTextSpan (
  IN CONST CHAR8 *Str,
  IN UINTN        ByteLen,
  IN UINT32       TargetEmPx,
  IN BOOLEAN      Bold
  );

UINT32
PablCanvasMeasureText (
  IN CONST CHAR8 *Str,
  IN UINT32       TargetEmPx,
  IN BOOLEAN      Bold
  );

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
  );

UINT32
PablCanvasDrawText (
  IN OUT PABL_CANVAS_CTX               *Ctx,
  IN     INT32                          X,
  IN     INT32                          Y,
  IN     CONST CHAR8                   *Str,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Color
  );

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
  );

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
  );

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
  );

INT32
PablCanvasMeasureBreedHeaderHeightForLang (
  IN CONST PABL_CANVAS_CTX *Ctx,
  IN UINT8                  Lang
  );

INT32
PablCanvasMeasureBreedHeaderHeight (
  IN CONST PABL_CANVAS_CTX *Ctx
  );

INT32
PablCanvasDrawBreedHeaderForLang (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     UINT8            Lang,
  IN     CONST CHAR8     *BreadcrumbTitle,
  IN     CONST CHAR8     *RightExtraBadge OPTIONAL,
  IN     BOOLEAN          IsDangerAccent
  );

INT32
PablCanvasDrawBreedHeader (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     CONST CHAR8     *BreadcrumbTitle,
  IN     CONST CHAR8     *RightExtraBadge OPTIONAL,
  IN     BOOLEAN          IsDangerAccent
  );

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
  );

typedef enum {
  PABL_ARROW_LEFT = 0,
  PABL_ARROW_RIGHT,
  PABL_ARROW_UP,
  PABL_ARROW_DOWN
} PABL_ARROW_DIR;

VOID
PablCanvasDrawScrollIndicator (
  IN OUT PABL_CANVAS_CTX *Ctx,
  IN     INT32            X,
  IN     INT32            Y,
  IN     INT32            W,
  IN     INT32            H,
  IN     PABL_ARROW_DIR   Dir
  );

#endif /* __PABL_CANVAS_H__ */
