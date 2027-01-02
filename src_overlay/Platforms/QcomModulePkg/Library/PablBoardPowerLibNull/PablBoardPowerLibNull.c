// SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
#include <Library/PablBoardPowerLib.h>

VOID
PablBoardPowerInit (VOID)
{
}

UINT64
PablBoardPowerRefreshMs (VOID)
{
  return 30000ULL;
}

PABL_POWER_STATE
PablBoardFormatPower (OUT CHAR8 *Msg, IN UINTN Size)
{
  return PablPowerUseDefault;
}

BOOLEAN
PablBoardCheckFirstWrite (VOID)
{
  return FALSE;
}

CONST CHAR8 *
PablBoardPowerFailure (VOID)
{
  return "Warning: battery's capacity is very low\n";
}

VOID
PablBoardPublishPower (IN PABL_PUBLISH_VAR Publish)
{
}
