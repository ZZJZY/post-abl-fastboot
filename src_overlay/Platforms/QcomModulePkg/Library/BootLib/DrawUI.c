/* Copyright (c) 2016-2019, The Linux Foundation. All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are
 * met:
 *   * Redistributions of source code must retain the above copyright
 *     notice, this list of conditions and the following disclaimer.
 *   * Redistributions in binary form must reproduce the above
 *     copyright notice, this list of conditions and the following
 *     disclaimer in the documentation and/or other materials provided
 *     with the distribution.
 *   * Neither the name of The Linux Foundation nor the names of its
 *     contributors may be used to endorse or promote products derived
 *     from this software without specific prior written permission.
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
#include <Library/DebugLib.h>
#include <Library/Debug.h>
#include <Library/DrawUI.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PablCanvas.h>
#include <Library/PablI18n.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UpdateDeviceTree.h>
#include <Protocol/GraphicsOutput.h>
#include <Uefi.h>

STATIC EFI_GRAPHICS_OUTPUT_PROTOCOL  *GraphicsOutputProtocol = NULL;
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL *LogoBlt = NULL;
STATIC EFI_GRAPHICS_OUTPUT_BLT_PIXEL *LogoBandBlt = NULL;
STATIC UINT32                         LogoBandY = 0U;
STATIC UINT32                         LogoBandHeight = 0U;

STATIC CONST EFI_GRAPHICS_OUTPUT_BLT_PIXEL mColors[] = {
  [BGR_WHITE]     = {0xff, 0xff, 0xff, 0x00},
  [BGR_BLACK]     = {0x00, 0x00, 0x00, 0x00},
  [BGR_ORANGE]    = {0x00, 0xa5, 0xff, 0x00},
  [BGR_YELLOW]    = {0x00, 0xd8, 0xff, 0x00},
  [BGR_RED]       = {0x30, 0x30, 0xe0, 0x00},
  [BGR_GREEN]     = {0x40, 0xe0, 0x00, 0x00},
  [BGR_BLUE]      = {0x8b, 0x4a, 0x0b, 0x00},
  [BGR_CYAN]      = {0xff, 0xd8, 0x30, 0x00},
  [BGR_SILVER]    = {0xa0, 0xa0, 0xa0, 0x00},
  [BGR_LIGHTBLUE] = {0xff, 0xbf, 0x4f, 0x00},
};

STATIC EFI_STATUS
EnsureGraphicsOutput (VOID)
{
  EFI_HANDLE ConsoleHandle = (EFI_HANDLE)NULL;

  if (GraphicsOutputProtocol != NULL) {
    return EFI_SUCCESS;
  }

  gBS->LocateProtocol (&gEfiGraphicsOutputProtocolGuid, NULL,
                       (VOID **)&GraphicsOutputProtocol);
  if (GraphicsOutputProtocol == NULL) {
    ConsoleHandle = gST->ConsoleOutHandle;
    if (ConsoleHandle != NULL) {
      gBS->HandleProtocol (ConsoleHandle, &gEfiGraphicsOutputProtocolGuid,
                           (VOID **)&GraphicsOutputProtocol);
    }
  }
  if (GraphicsOutputProtocol == NULL) {
    DEBUG ((EFI_D_ERROR, "Failed to get the graphics output protocol.\n"));
    return EFI_NOT_FOUND;
  }
  return EFI_SUCCESS;
}

EFI_GRAPHICS_OUTPUT_PROTOCOL *
PablGetGraphicsOutput (VOID)
{
  if (EFI_ERROR (EnsureGraphicsOutput ())) {
    return NULL;
  }
  return GraphicsOutputProtocol;
}

STATIC UINT32
GetResolutionWidth (VOID)
{
  if (EFI_ERROR (EnsureGraphicsOutput ())) {
    return 0U;
  }
  if ((GraphicsOutputProtocol->Mode == NULL) ||
      (GraphicsOutputProtocol->Mode->Info == NULL)) {
    return 0U;
  }
  return GraphicsOutputProtocol->Mode->Info->HorizontalResolution;
}

STATIC UINT32
GetResolutionHeight (VOID)
{
  if (EFI_ERROR (EnsureGraphicsOutput ())) {
    return 0U;
  }
  if ((GraphicsOutputProtocol->Mode == NULL) ||
      (GraphicsOutputProtocol->Mode->Info == NULL)) {
    return 0U;
  }
  return GraphicsOutputProtocol->Mode->Info->VerticalResolution;
}

STATIC VOID
FreeBootLogoBand (VOID)
{
  if (LogoBandBlt != NULL) {
    FreePool (LogoBandBlt);
    LogoBandBlt = NULL;
  }
  LogoBandY = 0U;
  LogoBandHeight = 0U;
}

STATIC VOID
RestoreBootLogoBand (VOID)
{
  EFI_STATUS Status;
  UINT32     Width;
  UINT32     Height;

  if ((LogoBandBlt == NULL) || (LogoBandHeight == 0U)) {
    return;
  }

  Width = GetResolutionWidth ();
  Height = GetResolutionHeight ();
  if (!Width || !Height || (LogoBandY >= Height)) {
    FreeBootLogoBand ();
    return;
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol, LogoBandBlt, EfiBltBufferToVideo, 0, 0, 0,
      LogoBandY, Width, LogoBandHeight,
      Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (EFI_ERROR (Status)) {
    FreeBootLogoBand ();
  }
}

STATIC EFI_STATUS
BackUpBootLogoBand (IN UINT32 BandY, IN UINT32 BandHeight)
{
  EFI_STATUS Status;
  UINT32     Width;
  UINT32     Height;
  UINT64     BufferSize;

  if (LogoBlt != NULL) {
    return EFI_SUCCESS;
  }
  if (LogoBandBlt != NULL) {
    if ((BandY >= LogoBandY) && (BandHeight <= LogoBandHeight) &&
        ((BandY - LogoBandY) <= (LogoBandHeight - BandHeight))) {
      return EFI_SUCCESS;
    }
    return BackUpBootLogoBltBuffer ();
  }

  Width = GetResolutionWidth ();
  Height = GetResolutionHeight ();
  if (!Width || !Height || (BandY >= Height) || (BandHeight == 0U)) {
    return EFI_UNSUPPORTED;
  }
  if (BandHeight > (Height - BandY)) {
    BandHeight = Height - BandY;
  }

  if (BandHeight > DivU64x64Remainder ((UINTN)~0, Width, NULL)) {
    return EFI_UNSUPPORTED;
  }
  BufferSize = MultU64x64 (Width, BandHeight);
  if (BufferSize >
      DivU64x32 ((UINTN)~0, sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL))) {
    return EFI_UNSUPPORTED;
  }

  LogoBandBlt = AllocatePool ((UINTN)BufferSize *
                              sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (LogoBandBlt == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol, LogoBandBlt, EfiBltVideoToBltBuffer, 0, BandY, 0,
      0, Width, BandHeight, Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (EFI_ERROR (Status)) {
    FreeBootLogoBand ();
    return Status;
  }

  LogoBandY = BandY;
  LogoBandHeight = BandHeight;
  return EFI_SUCCESS;
}

EFI_STATUS
BackUpBootLogoBltBuffer (VOID)
{
  EFI_STATUS Status;
  UINT32     Width;
  UINT32     Height;
  UINT64     BufferSize;

  if (LogoBlt != NULL) {
    return EFI_SUCCESS;
  }

  if (LogoBandBlt != NULL) {
    RestoreBootLogoBand ();
    FreeBootLogoBand ();
  }

  Width = GetResolutionWidth ();
  Height = GetResolutionHeight ();
  if (!Width || !Height) {
    DEBUG ((EFI_D_ERROR, "Failed to get width or height\n"));
    return EFI_UNSUPPORTED;
  }

  if (Height > DivU64x64Remainder ((UINTN)~0, Width, NULL)) {
    DEBUG ((EFI_D_ERROR, "Height * Width overflow\n"));
    return EFI_UNSUPPORTED;
  }
  BufferSize = MultU64x64 (Width, Height);
  if (BufferSize >
      DivU64x32 ((UINTN)~0, sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL))) {
    DEBUG ((EFI_D_ERROR,
            "BufferSize * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL) overflow\n"));
    return EFI_UNSUPPORTED;
  }

  LogoBlt = AllocatePool ((UINTN)BufferSize *
                          sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (LogoBlt == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol, LogoBlt, EfiBltVideoToBltBuffer, 0, 0, 0, 0,
      Width, Height, Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));

  if (Status != EFI_SUCCESS) {
    FreePool (LogoBlt);
    LogoBlt = NULL;
  }

  return Status;
}

VOID
RestoreBootLogoBitBuffer (VOID)
{
  EFI_STATUS Status;
  UINT32     Width;
  UINT32     Height;

  if (LogoBlt == NULL) {
    if (LogoBandBlt != NULL) {
      RestoreBootLogoBand ();
    }
    return;
  }

  Width = GetResolutionWidth ();
  Height = GetResolutionHeight ();
  if (!Width || !Height) {
    DEBUG ((EFI_D_ERROR, "Failed to get width or height\n"));
    return;
  }

  if (Height > DivU64x64Remainder ((UINTN)~0, Width, NULL)) {
    DEBUG ((EFI_D_ERROR, "Height * Width overflow\n"));
    return;
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol, LogoBlt, EfiBltBufferToVideo, 0, 0, 0, 0, Width,
      Height, Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));

  if (Status != EFI_SUCCESS) {
    FreePool (LogoBlt);
    LogoBlt = NULL;
  }
}

VOID
FreeBootLogoBltBuffer (VOID)
{
  if (LogoBlt != NULL) {
    FreePool (LogoBlt);
    LogoBlt = NULL;
  }
  FreeBootLogoBand ();
}

STATIC UINT32
SampleBannerAlpha (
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

  if ((Sx < 0) || (Sy < 0) || (Sx >= (INT32)BoxW) || (Sy >= (INT32)BoxH)) {
    return 0U;
  }
  ByteVal = AlphaData[(UINT32)Sy * RowBytes + ((UINT32)Sx >> 1U)];
  Nibble = (((UINT32)Sx & 1U) == 0U)
               ? (UINT8)(ByteVal >> 4U)
               : (UINT8)(ByteVal & 0x0FU);
  return (UINT32)Nibble * 17U;
}

STATIC VOID
BlitAaSpanToLocalBuffer (
  IN OUT EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Buf,
  IN     UINT32                         BufW,
  IN     UINT32                         BufH,
  IN     INT32                          StartX,
  IN     INT32                          LineTopY,
  IN     CONST CHAR8                   *Str,
  IN     UINTN                          ByteLen,
  IN     UINT32                         TargetEmPx,
  IN     BOOLEAN                        Bold,
  IN     EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg
  )
{
  UINTN  Pos = 0U;
  INT32  CurX = StartX;
  UINT32 Cp = 0U;

  while (PablDecodeUtf8Next (Str, &Pos, ByteLen, &Cp)) {
    CONST UINT8         *AlphaData = NULL;
    CONST PABL_AA_GLYPH *G;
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

    if ((Cp == (UINT32)'\r') || (Cp == (UINT32)'\n')) {
      continue;
    }

    G = PablAaLookupGlyph (Cp, Bold, &AlphaData);
    if (G == NULL) {
      CurX += (INT32)(((Cp < 0x80U ? 22U : PABL_AA_EM_SIZE) * TargetEmPx + 18U) /
                      PABL_AA_EM_SIZE);
      continue;
    }

    AdvPx = ((UINT32)G->Advance * TargetEmPx + 18U) / PABL_AA_EM_SIZE;
    BoxW = (UINT32)G->BoxW;
    BoxH = (UINT32)G->BoxH;
    if ((BoxW == 0U) || (BoxH == 0U) || (AlphaData == NULL)) {
      CurX += (INT32)AdvPx;
      continue;
    }

    DstX0 = CurX + (((INT32)G->BoxX * (INT32)TargetEmPx) / (INT32)PABL_AA_EM_SIZE);
    DstY0 = LineTopY + (((INT32)G->BoxY * (INT32)TargetEmPx) / (INT32)PABL_AA_EM_SIZE);
    DstW = (BoxW * TargetEmPx + 18U) / PABL_AA_EM_SIZE;
    if (DstW == 0U) {
      DstW = 1U;
    }
    DstH = (BoxH * TargetEmPx + 18U) / PABL_AA_EM_SIZE;
    if (DstH == 0U) {
      DstH = 1U;
    }

    VisX0 = (DstX0 > 0) ? DstX0 : 0;
    VisY0 = (DstY0 > 0) ? DstY0 : 0;
    VisX1 = ((DstX0 + (INT32)DstW) < (INT32)BufW) ? (DstX0 + (INT32)DstW) : (INT32)BufW;
    VisY1 = ((DstY0 + (INT32)DstH) < (INT32)BufH) ? (DstY0 + (INT32)DstH) : (INT32)BufH;

    RowBytes = (BoxW + 1U) >> 1U;
    for (py = VisY0; py < VisY1; py++) {
      UINT32 dy = (UINT32)(py - DstY0);
      UINT32 uy256 = (((dy * 2U + 1U) * BoxH * 128U) / DstH) + 128U;
      INT32  sy0 = (INT32)(uy256 >> 8U) - 1;
      UINT32 ty = uy256 & 0xFFU;
      EFI_GRAPHICS_OUTPUT_BLT_PIXEL *DstRow = Buf + ((UINTN)py * (UINTN)BufW);

      for (px = VisX0; px < VisX1; px++) {
        UINT32 dx = (UINT32)(px - DstX0);
        UINT32 ux256 = (((dx * 2U + 1U) * BoxW * 128U) / DstW) + 128U;
        INT32  sx0 = (INT32)(ux256 >> 8U) - 1;
        UINT32 tx = ux256 & 0xFFU;

        UINT32 s00 = SampleBannerAlpha (AlphaData, RowBytes, BoxW, BoxH, sx0,     sy0);
        UINT32 s10 = SampleBannerAlpha (AlphaData, RowBytes, BoxW, BoxH, sx0 + 1, sy0);
        UINT32 s01 = SampleBannerAlpha (AlphaData, RowBytes, BoxW, BoxH, sx0,     sy0 + 1);
        UINT32 s11 = SampleBannerAlpha (AlphaData, RowBytes, BoxW, BoxH, sx0 + 1, sy0 + 1);

        UINT32 Top = s00 * (256U - tx) + s10 * tx;
        UINT32 Bot = s01 * (256U - tx) + s11 * tx;
        UINT32 Alpha = (Top * (256U - ty) + Bot * ty + 32768U) >> 16U;
        if (Bold && (Cp >= 0x80U) && (Alpha > 0U)) {
          Alpha = (Alpha * 300U) >> 8U;
          if (Alpha > 255U) {
            Alpha = 255U;
          }
        }
        if (Alpha > 0U) {
          UINT32 Inv = 255U - Alpha;
          EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Dst = &DstRow[px];
          Dst->Blue  = (UINT8)(((UINT32)Fg.Blue  * Alpha + (UINT32)Dst->Blue  * Inv + 127U) / 255U);
          Dst->Green = (UINT8)(((UINT32)Fg.Green * Alpha + (UINT32)Dst->Green * Inv + 127U) / 255U);
          Dst->Red   = (UINT8)(((UINT32)Fg.Red   * Alpha + (UINT32)Dst->Red   * Inv + 127U) / 255U);
          Dst->Reserved = 0x00U;
        }
      }
    }

    CurX += (INT32)AdvPx;
  }
}

typedef struct {
  UINTN  StartOff;
  UINTN  ByteLen;
  UINT32 PixelWidth;
} BANNER_WRAP_LINE;

#define MAX_BANNER_WRAP_LINES 16U

STATIC UINTN
WrapUtf8Lines (
  IN  CONST CHAR8      *Msg,
  IN  UINT32            MaxPixelW,
  IN  UINT32            TargetEmPx,
  IN  BOOLEAN           Bold,
  OUT BANNER_WRAP_LINE *OutLines,
  IN  UINTN             MaxLines
  )
{
  UINTN ByteLen = AsciiStrLen (Msg);
  UINTN Pos = 0U;
  UINTN Count = 0U;

  while ((Pos < ByteLen) && (Count < MaxLines)) {
    UINTN   LineStart;
    UINTN   ScanPos;
    UINTN   BreakEnd = 0U;
    UINTN   BreakNext = 0U;
    UINT32  BreakW = 0U;
    BOOLEAN HasBreak = FALSE;
    UINT32  LineW = 0U;
    UINTN   EmitEnd;
    UINTN   NextPos;
    UINT32  EmitW;

    if (Msg[Pos] == '\r') {
      Pos++;
      continue;
    }
    if (Msg[Pos] == '\n') {
      OutLines[Count].StartOff = Pos;
      OutLines[Count].ByteLen = 0U;
      OutLines[Count].PixelWidth = 0U;
      Count++;
      Pos++;
      continue;
    }
    while ((Pos < ByteLen) && (Msg[Pos] == ' ')) {
      Pos++;
    }
    if (Pos >= ByteLen) {
      break;
    }

    LineStart = Pos;
    ScanPos = Pos;
    while (ScanPos < ByteLen) {
      UINTN  AfterCp = ScanPos;
      UINT32 Cp = 0U;
      UINT32 Adv;

      if (!PablDecodeUtf8Next (Msg, &AfterCp, ByteLen, &Cp)) {
        break;
      }
      if (Cp == (UINT32)'\r') {
        ScanPos = AfterCp;
        continue;
      }
      if (Cp == (UINT32)'\n') {
        EmitEnd = ScanPos;
        NextPos = AfterCp;
        EmitW = LineW;
        goto CommitLine;
      }

      Adv = PablCanvasMeasureTextSpan (Msg + ScanPos, AfterCp - ScanPos,
                                       TargetEmPx, Bold);
      if (((LineW + Adv) > MaxPixelW) && (ScanPos > LineStart)) {
        if (HasBreak && (BreakEnd > LineStart)) {
          EmitEnd = BreakEnd;
          NextPos = BreakNext;
          EmitW = BreakW;
        } else {
          EmitEnd = ScanPos;
          NextPos = ScanPos;
          EmitW = LineW;
        }
        goto CommitLine;
      }

      LineW += Adv;
      if (Cp == (UINT32)' ') {
        HasBreak = TRUE;
        BreakEnd = ScanPos;
        BreakNext = AfterCp;
        BreakW = LineW - Adv;
      } else if ((Cp >= 0x2E80U) || (Cp == (UINT32)'-') || (Cp == (UINT32)'/')) {
        HasBreak = TRUE;
        BreakEnd = AfterCp;
        BreakNext = AfterCp;
        BreakW = LineW;
      }
      ScanPos = AfterCp;
    }

    EmitEnd = ScanPos;
    NextPos = ScanPos;
    EmitW = LineW;

CommitLine:
    OutLines[Count].StartOff = LineStart;
    OutLines[Count].ByteLen = EmitEnd - LineStart;
    OutLines[Count].PixelWidth = EmitW;
    Count++;
    Pos = (NextPos > LineStart) ? NextPos : (LineStart + 1U);
  }

  return Count;
}

EFI_STATUS
DrawMenu (MENU_MSG_INFO *TargetMenu, UINT32 *pHeight)
{
  EFI_STATUS                     Status;
  UINT32                         Width = GetResolutionWidth ();
  UINT32                         Height = GetResolutionHeight ();
  UINT32                         RefDim;
  UINT32                         EmPx;
  UINT32                         LineH;
  UINT32                         BandH;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *BandBuf = NULL;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Bg;
  BANNER_WRAP_LINE               Lines[MAX_BANNER_WRAP_LINES];
  UINTN                          LineCount;
  UINTN                          i;

  if ((TargetMenu == NULL) || !Width || !Height) {
    return EFI_OUT_OF_RESOURCES;
  }
  if ((TargetMenu->FgColor >= ARRAY_SIZE (mColors)) ||
      (TargetMenu->BgColor >= ARRAY_SIZE (mColors))) {
    return EFI_INVALID_PARAMETER;
  }
  if (TargetMenu->Location >= Height) {
    return EFI_ABORTED;
  }

  Status = EnsureGraphicsOutput ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  RefDim = (Width < Height) ? Width : Height;
  EmPx = (RefDim * 24U) / 1080U;
  if (EmPx < 14U) {
    EmPx = 14U;
  } else if (EmPx > 46U) {
    EmPx = 46U;
  }
  if (TargetMenu->ScaleFactorType == BIG_FACTOR) {
    EmPx = (EmPx * 4U) / 3U;
  }
  LineH = PablCanvasLineHeight (EmPx);

  Fg = mColors[TargetMenu->FgColor];
  Bg = mColors[TargetMenu->BgColor];

  LineCount = WrapUtf8Lines (TargetMenu->Msg,
                             (Width > 32U) ? (Width - 32U) : Width,
                             EmPx,
                             (TargetMenu->ScaleFactorType == BIG_FACTOR),
                             Lines,
                             ARRAY_SIZE (Lines));
  if (LineCount == 0U) {
    LineCount = 1U;
    Lines[0].StartOff = 0U;
    Lines[0].ByteLen = 0U;
    Lines[0].PixelWidth = 0U;
  }

  BandH = (UINT32)LineCount * LineH;
  if (BandH > (Height - TargetMenu->Location)) {
    BandH = Height - TargetMenu->Location;
  }
  if (BandH == 0U) {
    return EFI_SUCCESS;
  }

  BandBuf = AllocatePool ((UINTN)Width * (UINTN)BandH *
                          sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (BandBuf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  for (i = 0U; i < ((UINTN)Width * (UINTN)BandH); i++) {
    BandBuf[i] = Bg;
  }

  for (i = 0U; i < LineCount; i++) {
    INT32 StartX = 16;
    if (TargetMenu->Attribute == ALIGN_RIGHT) {
      StartX = (Width > (Lines[i].PixelWidth + 16U))
                   ? (INT32)(Width - Lines[i].PixelWidth - 16U)
                   : 0;
    }
    if (Lines[i].ByteLen > 0U) {
      BlitAaSpanToLocalBuffer (
          BandBuf,
          Width,
          BandH,
          StartX,
          (INT32)((UINT32)i * LineH),
          TargetMenu->Msg + Lines[i].StartOff,
          Lines[i].ByteLen,
          EmPx,
          (TargetMenu->ScaleFactorType == BIG_FACTOR),
          Fg);
    }
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol,
      BandBuf,
      EfiBltBufferToVideo,
      0,
      0,
      0,
      TargetMenu->Location,
      Width,
      BandH,
      Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));

  FreePool (BandBuf);
  if (pHeight != NULL) {
    *pHeight = (UINT32)LineCount * LineH;
  }
  return Status;
}

/**
  Draw a horizontally centered anti-aliased UTF-8 banner directly over the
  first-screen boot splash with fixed pure-black background (does not follow
  daytime light RTC theme so it blends cleanly into OEM boot logos).
**/
EFI_STATUS
DrawCenteredBootBanner (IN CONST CHAR8 *Msg,
                        IN UINT32       ScaleFactorType,
                        IN UINT32       FgColor,
                        IN UINT32       BgColor,
                        IN UINT32       PosY)
{
  EFI_STATUS                     Status;
  UINT32                         Width = GetResolutionWidth ();
  UINT32                         Height = GetResolutionHeight ();
  UINT32                         RefDim;
  UINT32                         EmPx;
  UINT32                         LineH;
  UINT32                         LineGap = 4U;
  UINT32                         PadX;
  UINT32                         PadY;
  UINT32                         MaxTextW;
  BANNER_WRAP_LINE               Lines[MAX_BANNER_WRAP_LINES];
  UINTN                          LineCount;
  UINT32                         MaxLineW = 0U;
  UINT32                         BandH;
  UINT32                         PillX;
  UINT32                         PillW;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL *BandBuf = NULL;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Fg;
  EFI_GRAPHICS_OUTPUT_BLT_PIXEL  Bg;
  UINTN                          i;
  UINT32                         py;
  UINT32                         px;

  if ((Msg == NULL) || (Msg[0] == '\0') || !Width || !Height || (PosY >= Height)) {
    return EFI_INVALID_PARAMETER;
  }
  if ((FgColor >= ARRAY_SIZE (mColors)) || (BgColor >= ARRAY_SIZE (mColors))) {
    return EFI_INVALID_PARAMETER;
  }

  Status = EnsureGraphicsOutput ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  RefDim = (Width < Height) ? Width : Height;
  EmPx = (RefDim * 25U) / 1080U;
  if (EmPx < 14U) {
    EmPx = 14U;
  } else if (EmPx > 48U) {
    EmPx = 48U;
  }
  if (ScaleFactorType == BIG_FACTOR) {
    EmPx = (EmPx * 5U) / 4U;
  }

  LineH = PablCanvasLineHeight (EmPx);
  PadX = (EmPx * 2U) / 3U;
  PadY = (EmPx / 4U) + 2U;
  MaxTextW = (Width > (PadX * 4U)) ? ((Width * 88U) / 100U) : Width;

  LineCount = WrapUtf8Lines (Msg, MaxTextW, EmPx, TRUE,
                             Lines, ARRAY_SIZE (Lines));
  if (LineCount == 0U) {
    return EFI_SUCCESS;
  }

  for (i = 0U; i < LineCount; i++) {
    if (Lines[i].PixelWidth > MaxLineW) {
      MaxLineW = Lines[i].PixelWidth;
    }
  }

  BandH = ((UINT32)LineCount * LineH) +
          (((UINT32)LineCount - 1U) * LineGap) +
          (PadY * 2U);
  if (BandH > (Height - PosY)) {
    BandH = Height - PosY;
  }
  if (BandH == 0U) {
    return EFI_SUCCESS;
  }

  if (LogoBlt == NULL) {
    BackUpBootLogoBand (PosY, BandH);
  }

  BandBuf = AllocatePool ((UINTN)Width * (UINTN)BandH *
                          sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (BandBuf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol,
      BandBuf,
      EfiBltVideoToBltBuffer,
      0,
      PosY,
      0,
      0,
      Width,
      BandH,
      Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  if (EFI_ERROR (Status)) {
    ZeroMem (BandBuf, (UINTN)Width * (UINTN)BandH *
                      sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));
  }

  Fg = mColors[FgColor];
  Bg = mColors[BgColor]; /* Fixed #000000 pure black on first-screen boot splash */

  PillW = MaxLineW + (PadX * 2U);
  if (PillW > Width) {
    PillW = Width;
  }
  PillX = (Width - PillW) / 2U;

  for (py = 0U; py < BandH; py++) {
    EFI_GRAPHICS_OUTPUT_BLT_PIXEL *Row = BandBuf + ((UINTN)py * (UINTN)Width);
    for (px = PillX; px < (PillX + PillW); px++) {
      Row[px] = Bg;
    }
  }

  for (i = 0U; i < LineCount; i++) {
    UINT32 RowTop = PadY + ((UINT32)i * (LineH + LineGap));
    INT32  BltX = (Width > Lines[i].PixelWidth)
                      ? (INT32)((Width - Lines[i].PixelWidth) / 2U)
                      : 0;
    if ((RowTop < BandH) && (Lines[i].ByteLen > 0U)) {
      BlitAaSpanToLocalBuffer (
          BandBuf,
          Width,
          BandH,
          BltX,
          (INT32)RowTop,
          Msg + Lines[i].StartOff,
          Lines[i].ByteLen,
          EmPx,
          TRUE,
          Fg);
    }
  }

  Status = GraphicsOutputProtocol->Blt (
      GraphicsOutputProtocol,
      BandBuf,
      EfiBltBufferToVideo,
      0,
      0,
      0,
      PosY,
      Width,
      BandH,
      Width * sizeof (EFI_GRAPHICS_OUTPUT_BLT_PIXEL));

  FreePool (BandBuf);
  return Status;
}

EFI_STATUS
DrawCenteredBootBannerAtPct (IN CONST CHAR8 *Msg,
                             IN UINT32       ScaleFactorType,
                             IN UINT32       FgColor,
                             IN UINT32       BgColor,
                             IN UINT32       PosYPct,
                             OUT UINT32     *OutPosY OPTIONAL)
{
  UINT32 Height = GetResolutionHeight ();
  UINT32 PosY;

  if ((Height == 0U) || (PosYPct >= 100U)) {
    return EFI_INVALID_PARAMETER;
  }
  PosY = (UINT32)DivU64x32 (MultU64x32 (Height, PosYPct), 100U);
  if (OutPosY != NULL) {
    *OutPosY = PosY;
  }
  return DrawCenteredBootBanner (Msg, ScaleFactorType, FgColor, BgColor, PosY);
}

VOID
SetMenuMsgInfo (MENU_MSG_INFO *MenuMsgInfo,
                CHAR8         *Msg,
                UINT32         ScaleFactorType,
                UINT32         FgColor,
                UINT32         BgColor,
                UINT32         Attribute,
                UINT32         Location,
                UINT32         Action)
{
  if (MenuMsgInfo == NULL) {
    return;
  }
  AsciiStrnCpyS (MenuMsgInfo->Msg, sizeof (MenuMsgInfo->Msg),
                 (Msg != NULL) ? Msg : "", sizeof (MenuMsgInfo->Msg) - 1U);
  MenuMsgInfo->ScaleFactorType = ScaleFactorType;
  MenuMsgInfo->FgColor = FgColor;
  MenuMsgInfo->BgColor = BgColor;
  MenuMsgInfo->Attribute = Attribute;
  MenuMsgInfo->Location = Location;
  MenuMsgInfo->Action = Action;
}

EFI_STATUS
UpdateMsgBackground (MENU_MSG_INFO *MenuMsgInfo, UINT32 NewBgColor)
{
  MENU_MSG_INFO TempMsg;

  if (MenuMsgInfo == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (&TempMsg, sizeof (TempMsg));
  SetMenuMsgInfo (&TempMsg, MenuMsgInfo->Msg,
                  MenuMsgInfo->ScaleFactorType, MenuMsgInfo->FgColor,
                  NewBgColor, MenuMsgInfo->Attribute, MenuMsgInfo->Location,
                  MenuMsgInfo->Action);
  return DrawMenu (&TempMsg, NULL);
}

VOID
DrawMenuInit (VOID)
{
  EFI_STATUS Status;
  BOOLEAN    FirstMenuEntry = (LogoBlt == NULL);

  Status = BackUpBootLogoBltBuffer ();
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_VERBOSE, "Backup the boot logo blt buffer failed: %r\n",
            Status));
  }

  /*
   * Only clear the full framebuffer on the very first transition from the
   * boot logo into UI mode. Subsequent page switches render full off-screen
   * Canvas viewports atomically without flashing or wiping the bottom 1/3 log.
   */
  if (FirstMenuEntry && (gST != NULL) && (gST->ConOut != NULL)) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }
  PablCanvasEnsureReady ();
}
