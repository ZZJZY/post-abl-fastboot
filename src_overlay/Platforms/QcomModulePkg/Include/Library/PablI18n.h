#ifndef __PABL_I18N_H__
#define __PABL_I18N_H__

#include <Uefi.h>
#include <Library/PablI18nIds.h>

#define PABL_UI_LANG_EN   0U
#define PABL_UI_LANG_ZH   1U
#define PABL_UI_LANG_MAX  2U

#define PABL_AA_EM_SIZE      36U
#define PABL_AA_LINE_HEIGHT  42U
#define PABL_AA_BASELINE_Y   30U
#define PABL_AA_ASCII_START  0x20U
#define PABL_AA_ASCII_END    0x7EU

typedef struct {
  UINT32 CodePoint;
  UINT32 DataOffset;
  UINT8  Advance;
  INT8   BoxX;
  INT8   BoxY;
  UINT8  BoxW;
  UINT8  BoxH;
  UINT8  Reserved[3];
} PABL_AA_GLYPH;

UINT8
PablI18nGetLanguage (
  VOID
  );

VOID
PablI18nSetLanguage (
  IN UINT8 Lang
  );

CONST CHAR8 *
PablI18nGetLangCode (
  IN UINT8 Lang
  );

CONST CHAR8 *
PablStr (
  IN PABL_STR_ID Id
  );

CONST CHAR8 *
PablStrForLang (
  IN UINT8       Lang,
  IN PABL_STR_ID Id
  );

CONST PABL_AA_GLYPH *
PablAaLookupGlyph (
  IN  UINT32        CodePoint,
  IN  BOOLEAN       Bold,
  OUT CONST UINT8 **OutAlphaData
  );

UINTN
PablAaGetCjkGlyphCount (
  VOID
  );

#endif /* __PABL_I18N_H__ */
