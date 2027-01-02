// SPDX-License-Identifier: LicenseRef-PABL-FB-NonCommercial
#pragma once

#include <Uefi.h>

typedef enum {
  PablPowerUseDefault,
  PablPowerUnknown,
  PablPowerReady,
  PablPowerLow,
  PablPowerDenied
} PABL_POWER_STATE;

typedef VOID (*PABL_PUBLISH_VAR) (IN CONST CHAR8 *Name, IN CONST CHAR8 *Value);

VOID PablBoardPowerInit (VOID);
UINT64 PablBoardPowerRefreshMs (VOID);
PABL_POWER_STATE PablBoardFormatPower (OUT CHAR8 *Msg, IN UINTN Size);

// Display queries may report an estimate. Only a live check may authorize writes.
BOOLEAN PablBoardCheckPower (OUT UINT32 *Voltage);
BOOLEAN PablBoardQueryPower (OUT UINT32 *Voltage);
BOOLEAN PablBoardCheckFirstWrite (VOID);
CONST CHAR8 *PablBoardPowerFailure (VOID);
VOID PablBoardPublishPower (IN PABL_PUBLISH_VAR Publish);
