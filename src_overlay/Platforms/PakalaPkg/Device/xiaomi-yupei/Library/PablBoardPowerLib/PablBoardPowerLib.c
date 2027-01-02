// SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
#include <Library/BaseLib.h>
#include <Library/PablBoardPowerLib.h>
#include <Library/PablI18n.h>
#include <Library/PrintLib.h>
#include "PablBatteryCheck.h"

STATIC CHAR8 mVoltageSource[24];
STATIC CHAR8 mBootVoltage[24];

VOID
PablBoardPowerInit (VOID)
{
  CONST CHAR8 *Source;
  YupeiCaptureBootVoltage ();
  YupeiPowerSnapshot ();
  YupeiDisplayMv (TRUE, &Source);
}

UINT64
PablBoardPowerRefreshMs (VOID)
{
  return 5000ULL;
}

BOOLEAN
PablBoardCheckFirstWrite (VOID)
{
  return TRUE;
}

CONST CHAR8 *
PablBoardPowerFailure (VOID)
{
  return "Battery check failed or reading unavailable";
}

BOOLEAN
PablBoardCheckPower (OUT UINT32 *Voltage)
{
  EFI_CHARGER_EX_FLASH_INFO Info;
  PABL_BATTERY_RESULT Result = PablCheckBattery (&Info);
  *Voltage = Info.BattCurrVoltage;
  return Result == PablBatteryOk;
}

STATIC UINT32
DisplayVoltage (OUT CONST CHAR8 **Source)
{
  UINT32 Mv = YupeiReadAdcMv ();
  *Source = "vadc";
  return Mv != 0 ? Mv : YupeiDisplayMv (FALSE, Source);
}

BOOLEAN
PablBoardQueryPower (OUT UINT32 *Voltage)
{
  CONST CHAR8 *Source;
  BOOLEAN Ok = YupeiQueryPower (Voltage, &Source);
  if (*Voltage == 0) {
    *Voltage = DisplayVoltage (&Source);
  }
  AsciiStrCpyS (mVoltageSource, sizeof (mVoltageSource), Source);
  return Ok;
}

VOID
PablBoardPublishPower (IN PABL_PUBLISH_VAR Publish)
{
  Publish ("battery-voltage-source", mVoltageSource);
  Publish ("battery-vadc", YupeiAdcReport ());
  Publish ("battery-charger-init", YupeiChargeReport ());
  if (YupeiBootMv () != 0U) {
    AsciiSPrint (mBootVoltage, sizeof (mBootVoltage), "%u", YupeiBootMv ());
  } else {
    AsciiStrCpyS (mBootVoltage, sizeof (mBootVoltage), "unavailable");
  }
  Publish ("battery-voltage-boot", mBootVoltage);
}

STATIC UINT32
DirectVoltage (VOID)
{
  EFI_CHARGER_EX_PROTOCOL *Charger = NULL;
  BOOLEAN Present = FALSE;
  UINT32 Mv = 0;

  if (gBS->LocateProtocol (&gChargerExProtocolGuid, NULL, (VOID **)&Charger) == EFI_SUCCESS &&
      Charger != NULL && Charger->Revision >= CHARGER_EX_REVISION &&
      Charger->GetBatteryPresence != NULL && Charger->GetBatteryVoltage != NULL &&
      Charger->GetBatteryPresence (&Present) == EFI_SUCCESS && Present == TRUE &&
      Charger->GetBatteryVoltage (&Mv) == EFI_SUCCESS &&
      PablBatteryMvInRange (Mv) && Mv != YUPEI_PLACEHOLDER_MV) {
    return Mv;
  }
  return 0;
}

PABL_POWER_STATE
PablBoardFormatPower (OUT CHAR8 *Msg, IN UINTN Size)
{
  EFI_CHARGER_EX_FLASH_INFO Info;
  PABL_BATTERY_RESULT Result = PablCheckBattery (&Info);
  CONST CHAR8 *Source;
  UINT32 Mv;

  if (Result == PablBatteryUnknown || Result == PablBatteryUnverified) {
    Mv = DisplayVoltage (&Source);
    if (Mv != 0) {
      AsciiSPrint (Msg, Size, PablStr (STR_BATT_MV_FMT), Mv);
      AsciiStrCatS (Msg, Size, "  ");
      AsciiStrCatS (Msg, Size, Source);
    } else if (Result == PablBatteryUnknown && (Mv = DirectVoltage ()) != 0) {
      AsciiSPrint (Msg, Size, PablStr (STR_BATT_MV_FMT), Mv);
    } else if (YupeiBootMv () != 0) {
      AsciiSPrint (Msg, Size, PablStr (STR_BATT_MV_FMT), YupeiBootMv ());
      AsciiStrCatS (Msg, Size, " (XBL)");
    }
    return PablPowerUnknown;
  }

  AsciiSPrint (Msg, Size, PablStr (STR_BATT_FLASH_FMT),
               Info.BattCurrVoltage, Info.BattRequiredVoltage,
               Result == PablBatteryOk ? PablStr (STR_BATT_OK) :
               Result == PablBatteryLow ? PablStr (STR_BATT_LOW_WARN) :
                                          PablStr (STR_OEM_VAL_UNAVAIL));
  if (Result == PablBatteryOk) {
    return PablPowerReady;
  }
  return Result == PablBatteryLow ? PablPowerLow : PablPowerDenied;
}
