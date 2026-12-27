#include <Library/BaseLib.h>
#include <Library/PablI18n.h>
#include "PablI18nData.h"

STATIC UINT8 mCurrentUiLang = PABL_UI_LANG_EN;

UINT8
PablI18nGetLanguage (
  VOID
  )
{
  return mCurrentUiLang;
}

VOID
PablI18nSetLanguage (
  IN UINT8 Lang
  )
{
  if (Lang >= PABL_UI_LANG_MAX) {
    mCurrentUiLang = PABL_UI_LANG_EN;
  } else {
    mCurrentUiLang = Lang;
  }
}

CONST CHAR8 *
PablI18nGetLangCode (
  IN UINT8 Lang
  )
{
  switch (Lang) {
  case PABL_UI_LANG_ZH:
    return "zh";
  case PABL_UI_LANG_EN:
  default:
    return "en";
  }
}

CONST CHAR8 *
PablStrForLang (
  IN UINT8       Lang,
  IN PABL_STR_ID Id
  )
{
  if ((UINTN)Id >= (UINTN)PABL_STR_ID_MAX) {
    return "";
  }

  if (Lang == PABL_UI_LANG_ZH) {
    return mPablStringsZh[Id];
  }
  return mPablStringsEn[Id];
}

CONST CHAR8 *
PablStr (
  IN PABL_STR_ID Id
  )
{
  return PablStrForLang (mCurrentUiLang, Id);
}

CONST PABL_AA_GLYPH *
PablAaLookupGlyph (
  IN  UINT32        CodePoint,
  IN  BOOLEAN       Bold,
  OUT CONST UINT8 **OutAlphaData
  )
{
  CONST PABL_AA_GLYPH *Glyph = NULL;

  if (OutAlphaData != NULL) {
    *OutAlphaData = NULL;
  }

  if ((CodePoint >= PABL_AA_ASCII_START) && (CodePoint <= PABL_AA_ASCII_END)) {
    UINTN Idx = (UINTN)(CodePoint - PABL_AA_ASCII_START);
    if (Idx < PABL_AA_ASCII_COUNT) {
      Glyph = Bold ? &mPablAaAsciiBold[Idx] : &mPablAaAsciiRegular[Idx];
      if ((OutAlphaData != NULL) && (Glyph->DataOffset < PABL_AA_POOL_BYTES)) {
        *OutAlphaData = &mPablAaGlyphAlphaPool[Glyph->DataOffset];
      }
      return Glyph;
    }
  }

  if ((CodePoint >= 0x80U) && (PABL_AA_CJK_COUNT > 0U)) {
    UINTN Lo = 0U;
    UINTN Hi = PABL_AA_CJK_COUNT;

    while (Lo < Hi) {
      UINTN Mid = Lo + ((Hi - Lo) / 2U);
      UINT32 MidCp = mPablAaCjkGlyphs[Mid].CodePoint;
      if (MidCp == CodePoint) {
        Glyph = &mPablAaCjkGlyphs[Mid];
        if ((OutAlphaData != NULL) && (Glyph->DataOffset < PABL_AA_POOL_BYTES)) {
          *OutAlphaData = &mPablAaGlyphAlphaPool[Glyph->DataOffset];
        }
        return Glyph;
      }
      if (MidCp < CodePoint) {
        Lo = Mid + 1U;
      } else {
        Hi = Mid;
      }
    }
  }

  return NULL;
}

UINTN
PablAaGetCjkGlyphCount (
  VOID
  )
{
  return (UINTN)PABL_AA_CJK_COUNT;
}
