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
 * Copyright (c) 2022-2023 Qualcomm Innovation Center, Inc. All rights reserved.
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
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/Debug.h>
#include <Library/DeviceInfo.h>
#include <Library/DrawUI.h>
#include <Library/FastbootMenu.h>
#include <Library/PartitionTableUpdate.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/KeyPad.h>
#include <Library/LinuxLoaderLib.h>
#include <Library/MenuKeysDetection.h>
#include <Library/PablI18n.h>
#include <Library/Recovery.h>
#include <Library/ShutdownServices.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UnlockMenu.h>
#include <Library/BootLinux.h>
#include <Library/VerifiedBootMenu.h>
#include <Library/Board.h>
#include <Library/OemPlatformLib.h>
#include <Uefi.h>

#include <Protocol/EFIVerifiedBoot.h>

STATIC UINT64 StartTimer;
STATIC EFI_EVENT CallbackKeyDetection;
STATIC BOOLEAN mWaitForKeyRelease = FALSE;

STATIC VOID
TogglePrimaryBootOs (VOID)
{
  EFI_STATUS Status;
  UINT8      CurrentTarget = GetPrimaryBootTarget ();
  UINT8      NewTarget = (UINT8)((CurrentTarget + 1U) % 3U);

  Status = SetPrimaryBootTarget (NewTarget);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "TogglePrimaryBootOs: persist to misc failed: %r\n", Status));
  }
}

STATIC VOID
ToggleUiProfileMode (VOID)
{
  EFI_STATUS Status;
  UINT8      CurrentProfile = GetUiProfileConfig ();
  UINT8      NewProfile;

  /* From Minimal UI's "Console UI" button, always jump directly to Console;
   * in Settings, cycle Auto (0) -> Minimal (1) -> Console (2) -> Auto (0). */
  if (GetFastbootActiveUiProfile () == PABL_UI_PROFILE_MINIMAL) {
    NewProfile = PABL_UI_PROFILE_CONSOLE;
  } else if (CurrentProfile == PABL_UI_PROFILE_AUTO) {
    NewProfile = PABL_UI_PROFILE_MINIMAL;
  } else if (CurrentProfile == PABL_UI_PROFILE_MINIMAL) {
    NewProfile = PABL_UI_PROFILE_CONSOLE;
  } else {
    NewProfile = PABL_UI_PROFILE_AUTO;
  }

  Status = SetUiProfileConfig (NewProfile);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "ToggleUiProfileMode: persist to misc failed: %r\n",
            Status));
    return;
  }

  DEBUG ((EFI_D_WARN,
          "[Fastboot] UI profile set to %a\n",
          GetUiProfileName (NewProfile)));
}

STATIC VOID
ToggleColorMode (VOID)
{
  EFI_STATUS Status;
  UINT8      CurrentMode = GetColorModeConfig ();
  UINT8      NewMode = (UINT8)((CurrentMode + 1U) % PABL_COLOR_MODE_MAX);

  Status = SetColorModeConfig (NewMode);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "ToggleColorMode: persist to misc failed: %r\n",
            Status));
    return;
  }

  DEBUG ((EFI_D_WARN,
          "[Fastboot] Color mode set to %a\n",
          GetColorModeName (NewMode)));
}

STATIC VOID
ToggleBootSplashMode (VOID)
{
  EFI_STATUS Status;
  UINT8      CurrentMode;
  UINT8      NewMode;

  CurrentMode = GetEffectiveBootSplashMode ();
  if (IsBootSplashStateWarnSupported ()) {
    NewMode = (UINT8)((CurrentMode + 1U) % PABL_BOOT_SPLASH_MAX);
  } else {
    NewMode = (CurrentMode == PABL_BOOT_SPLASH_NONE)
                  ? PABL_BOOT_SPLASH_EXECUTING
                  : PABL_BOOT_SPLASH_NONE;
  }

  Status = SetBootSplashModeConfig (NewMode);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "ToggleBootSplashMode: persist to misc failed: %r\n",
            Status));
    return;
  }

  DEBUG ((EFI_D_WARN,
          "[Fastboot] Boot splash mode set to %a\n",
          GetBootSplashModeName (NewMode)));
}

STATIC VOID
ToggleScreenLogDisplay (VOID)
{
  EFI_STATUS Status;
  BOOLEAN    NewState = !IsScreenLogDisplayEnabled ();

  Status = SetScreenLogDisplayEnabled (NewState);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "ToggleScreenLogDisplay: persist to misc failed: %r\n",
            Status));
    return;
  }

  DEBUG ((EFI_D_WARN,
          "[Fastboot] Early screen log display set to %u (persistent)\n",
          NewState ? 1U : 0U));
}

STATIC VOID
SwitchToAlternateSlotAndReboot (VOID)
{
  Slot CurrentSlot = GetCurrentSlotSuffix ();
  Slot TargetSlot = {{L"_a"}};

  if (StrCmp (CurrentSlot.Suffix, L"_a") == 0) {
    StrnCpyS (TargetSlot.Suffix, ARRAY_SIZE (TargetSlot.Suffix), L"_b", 2);
  }
  if (EFI_ERROR (SetActiveSlot (&TargetSlot, TRUE))) {
    DEBUG ((EFI_D_ERROR, "Failed to switch active slot\n"));
    return;
  }
  RebootDevice (NORMAL_MODE);
}

typedef VOID (*Keys_Action_Func) (OPTION_MENU_INFO *gMsgInfo);

/* Device's action when the volume or power key is pressed
 * Up_Action_Func:   The device's action when the volume up key is pressed
 * Down_Action_Func: The device's action when the volume down key is pressed
 * Enter_Action_Func: The device's action when the power up key is pressed
 */
typedef struct {
  Keys_Action_Func Up_Action_Func;
  Keys_Action_Func Down_Action_Func;
  Keys_Action_Func Enter_Action_Func;
} PAGES_ACTION;

/* Exit the key's detection */
VOID ExitMenuKeysDetection (VOID)
{
  if (IsEnableDisplayMenuFlagSupported ()) {
    /* Close the timer and event */
    if (CallbackKeyDetection) {
      gBS->SetTimer (CallbackKeyDetection, TimerCancel, 0);
      gBS->CloseEvent (CallbackKeyDetection);
      CallbackKeyDetection = NULL;
    }
    DEBUG ((EFI_D_VERBOSE, "Exit key detection timer\n"));

    /* Clear the screen */
    gST->ConOut->ClearScreen (gST->ConOut);

    /* Show boot logo */
    RestoreBootLogoBitBuffer ();

    /* Lift temporary GUI suppression so bare FbCon obeys DisableScreenLog
     * between PABL-FB GUI exit and Linux Kernel Handoff. */
    SetScreenLogTemporarySuppress (FALSE);
  }
}

/* Waiting for exit the menu keys' detection
 * The CallbackKeyDetection would be null when the device is timeout
 * or the user chooses to exit keys' detection.
 * Clear the screen and show the penguin on the screen
 */
VOID WaitForExitKeysDetection (VOID)
{
  if (IsEnableDisplayMenuFlagSupported ()) {
    /* Waiting for exit menu keys detection if there is no any usr action
    * otherwise it will do the action base on the keys detection event
    */
    while (CallbackKeyDetection) {
      MicroSecondDelay (10000);
    }
  }
}

STATIC VOID
StartRpmbResetRollbackFlow (VOID)
{
  EFI_STATUS Status;

  if (GetDeviceInfoSource () != DEVICE_INFO_SOURCE_RPMB) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Reset Rollback unavailable: RPMB DeviceInfo source is %a\n",
            GetDeviceInfoSourceString ()));
    return;
  }

  Status = DisplayRpmbConfirmMenu (DISPLAY_MENU_RPMB_RESET_ROLLBACK, NULL, NULL);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Unable to show Reset Rollback confirm menu: %r\n",
            Status));
  }
}

STATIC VOID
StartRpmbToggleRegionFlow (VOID)
{
  EFI_STATUS Status;
  CHAR8      CurrentRegion[32] = "";
  CHAR8      TargetRegion[32] = "";

  if (!OemPlatformSupportsRpmbRegionToggle ()) {
    DEBUG ((EFI_D_WARN,
            "[Fastboot] Toggle Region is not supported on this platform\n"));
    return;
  }

  if (GetDeviceInfoSource () != DEVICE_INFO_SOURCE_RPMB) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Toggle Region unavailable: RPMB DeviceInfo source is %a\n",
            GetDeviceInfoSourceString ()));
    return;
  }

  Status = OemPlatformGetRpmbRegionTogglePlan (GetOemBootOps (),
                                               CurrentRegion,
                                               sizeof (CurrentRegion),
                                               TargetRegion,
                                               sizeof (TargetRegion));
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_WARN,
            "[Fastboot] Toggle Region requires valid RPMB region (got %a, %r)\n",
            (CurrentRegion[0] != '\0') ? CurrentRegion : "unavailable",
            Status));
    return;
  }

  Status = DisplayRpmbConfirmMenu (DISPLAY_MENU_RPMB_TOGGLE_REGION,
                                   CurrentRegion,
                                   TargetRegion);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Unable to show Toggle Region confirm menu: %r\n",
            Status));
  }
}

STATIC VOID
StartRpmbLockUnlockFlow (IN UINT32 UnlockType, IN BOOLEAN UnlockState)
{
  EFI_STATUS Status;
  BOOLEAN    CurrentUnlocked;
  UINT32     AllowUnlock = 0U;

  if (GetDeviceInfoSource () != DEVICE_INFO_SOURCE_RPMB) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] %a unavailable: RPMB DeviceInfo source is %a\n",
            UnlockState ? "Unlock" : "Lock",
            GetDeviceInfoSourceString ()));
    return;
  }

  CurrentUnlocked = (UnlockType == UNLOCK_CRITICAL) ? IsUnlockCritical ()
                                                      : IsUnlocked ();
  if (CurrentUnlocked == UnlockState) {
    DEBUG ((EFI_D_WARN,
            "[Fastboot] Device %a is already %a\n",
            (UnlockType == UNLOCK_CRITICAL) ? "critical" : "bootloader",
            UnlockState ? "unlocked" : "locked"));
    return;
  }

  if (UnlockState) {
    Status = ReadAllowUnlockFlag (&AllowUnlock);
    if (EFI_ERROR (Status) || (AllowUnlock == 0U)) {
      DEBUG ((EFI_D_WARN,
              "[Fastboot] Flashing Unlock is not allowed (FRP=%u, status=%r)\n",
              AllowUnlock, Status));
      return;
    }
  }

  Status = DisplayUnlockMenu ((INTN)UnlockType, UnlockState);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Unable to show %a menu (type=%u): %r\n",
            UnlockState ? "unlock" : "lock", UnlockType, Status));
  }
}

STATIC VOID
ToggleRpmbOemUnlockSwitch (IN OPTION_MENU_INFO *MsgInfo)
{
  EFI_STATUS Status;
  UINT32     CurAllow = 0U;
  BOOLEAN    NewAllow;

  Status = ReadAllowUnlockFlag (&CurAllow);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Failed to read FRP OEM Unlock Switch: %r\n",
            Status));
    return;
  }

  NewAllow = (CurAllow == 0U);
  Status = WriteAllowUnlockFlag (NewAllow);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Failed to write FRP OEM Unlock Switch: %r\n",
            Status));
    return;
  }

  RefreshFastbootRpmbSubmenu (MsgInfo);
  DEBUG ((EFI_D_WARN,
          "[Fastboot] FRP OEM Unlock Switch: 0x%02x (%a)\n",
          NewAllow ? 0x01U : 0x00U,
          NewAllow ? "Allow" : "Dismiss"));
}

STATIC VOID
StartAvb2PassthroughToggleFlow (VOID)
{
  EFI_STATUS Status;
  BOOLEAN    TargetEnable;

  if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
    return;
  }

  if (!IsAvb2ModeDetected ()) {
    DEBUG ((EFI_D_WARN,
            "[Fastboot] AVB2 Passthrough unavailable: vbmeta absent (NO_AVB)\n"));
    return;
  }

  TargetEnable = !IsAvb2PassthroughEnabled ();
  Status = DisplayVbModeConfirmMenu (DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH,
                                     TargetEnable);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Unable to show AVB2 Passthrough confirm menu: %r\n",
            Status));
  }
}

STATIC VOID
StartNoAvbOrangeToggleFlow (VOID)
{
  EFI_STATUS Status;
  BOOLEAN    TargetEnable;

  if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
    return;
  }

  if (!IsNoAvbRealOrangeEligible ()) {
    DEBUG ((EFI_D_WARN,
            "[Fastboot] NO_AVB ORANGE unavailable (requires NO_AVB + unlocked + valid DeviceInfo)\n"));
    return;
  }

  TargetEnable = !IsNoAvbOrangeModeEnabled ();
  Status = DisplayVbModeConfirmMenu (DISPLAY_MENU_CONFIRM_NOAVB_ORANGE,
                                     TargetEnable);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR,
            "[Fastboot] Unable to show NO_AVB ORANGE confirm menu: %r\n",
            Status));
  }
}

STATIC VOID
UpdateDeviceStatus (OPTION_MENU_INFO *MsgInfo, INTN Reason)
{
  CHAR8 FfbmPageBuffer[FFBM_MODE_BUF_SIZE] = "";
  EFI_STATUS Status = EFI_SUCCESS;
  EFI_GUID Ptype = gEfiMiscPartitionGuid;
  MemCardType CardType = UNKNOWN;

  switch (Reason) {
  case FASTBOOT_SUBMENU_REBOOT:
    mWaitForKeyRelease = TRUE;
    EnterFastbootSubmenu (MsgInfo, FASTBOOT_MENU_PAGE_REBOOT);
    return;
  case FASTBOOT_SUBMENU_RPMB:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    mWaitForKeyRelease = TRUE;
    EnterFastbootSubmenu (MsgInfo, FASTBOOT_MENU_PAGE_RPMB);
    return;
  case FASTBOOT_SUBMENU_DEVINFO:
    mWaitForKeyRelease = TRUE;
    EnterFastbootSubmenu (MsgInfo, FASTBOOT_MENU_PAGE_DEVINFO);
    return;
  case FASTBOOT_SUBMENU_LOGS:
    mWaitForKeyRelease = TRUE;
    EnterFastbootSubmenu (MsgInfo, FASTBOOT_MENU_PAGE_LOGS);
    return;
  case FASTBOOT_SUBMENU_SETTINGS:
    mWaitForKeyRelease = TRUE;
    EnterFastbootSubmenu (MsgInfo, FASTBOOT_MENU_PAGE_SETTINGS);
    return;
  case FASTBOOT_SUBMENU_BACK:
    mWaitForKeyRelease = TRUE;
    ExitFastbootSubmenu (MsgInfo);
    return;
  case NOACTION:
    mWaitForKeyRelease = TRUE;
    return;
  case TOGGLE_PRIMARY_OS:
    mWaitForKeyRelease = TRUE;
    TogglePrimaryBootOs ();
    RefreshFastbootMenuLanguage ();
    return;
  case TOGGLE_UI_PROFILE:
    mWaitForKeyRelease = TRUE;
    ToggleUiProfileMode ();
    RefreshFastbootUiProfile ();
    return;
  case TOGGLE_COLOR_MODE:
    mWaitForKeyRelease = TRUE;
    ToggleColorMode ();
    RefreshFastbootMenuLanguage ();
    return;
  case TOGGLE_BOOT_SPLASH:
    mWaitForKeyRelease = TRUE;
    ToggleBootSplashMode ();
    RefreshFastbootMenuLanguage ();
    return;
  case TOGGLE_SCREEN_LOG:
    mWaitForKeyRelease = TRUE;
    ToggleScreenLogDisplay ();
    RefreshFastbootMenuLanguage ();
    return;
  case TOGGLE_UI_LANGUAGE:
    {
      UINT8 NewLang = (GetUiLanguage () == PABL_UI_LANG_ZH)
                          ? PABL_UI_LANG_EN
                          : PABL_UI_LANG_ZH;
      Status = SetUiLanguage (NewLang);
      if (EFI_ERROR (Status)) {
        DEBUG ((EFI_D_ERROR,
                "[Fastboot] SetUiLanguage persist to misc failed: %r\n",
                Status));
        PablI18nSetLanguage (NewLang);
      }
      mWaitForKeyRelease = TRUE;
      RefreshFastbootMenuLanguage ();
      DEBUG ((EFI_D_WARN,
              "[Fastboot] UI language set to %a\n",
              PablI18nGetLangCode (NewLang)));
    }
    return;
  case RPMB_RESET_ROLLBACK:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbResetRollbackFlow ();
    return;
  case RPMB_TOGGLE_REGION:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbToggleRegionFlow ();
    return;
  case RPMB_TOGGLE_OEM_UNLOCK:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    mWaitForKeyRelease = TRUE;
    ToggleRpmbOemUnlockSwitch (MsgInfo);
    return;
  case RPMB_UNLOCK_BOOTLOADER:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbLockUnlockFlow (UNLOCK, TRUE);
    return;
  case RPMB_LOCK_BOOTLOADER:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbLockUnlockFlow (UNLOCK, FALSE);
    return;
  case RPMB_UNLOCK_CRITICAL:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbLockUnlockFlow (UNLOCK_CRITICAL, TRUE);
    return;
  case RPMB_LOCK_CRITICAL:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      return;
    }
    StartRpmbLockUnlockFlow (UNLOCK_CRITICAL, FALSE);
    return;
  case RPMB_CONFIRM_RESET_ROLLBACK:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      ResumeFastbootMenu ();
      return;
    }
    Status = ClearAllRollbackIndices ();
    ResumeFastbootMenu ();
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR,
              "[Fastboot] Failed to clear RPMB rollback indices: %r\n",
              Status));
    } else {
      DEBUG ((EFI_D_WARN,
              "[Fastboot] Cleared RPMB rollback indices: 0..31 (no reboot)\n"));
    }
    return;
  case RPMB_CONFIRM_TOGGLE_REGION:
    if (!FixedPcdGetBool (PcdPablNoAvbSupported)) {
      ResumeFastbootMenu ();
      return;
    }
    {
      CHAR8 NewRegion[32] = "";
      Status = OemPlatformToggleRpmbRegion (GetOemBootOps (),
                                            WriteDeviceInfoOemPayload,
                                            NewRegion,
                                            sizeof (NewRegion));
      ResumeFastbootMenu ();
      if (EFI_ERROR (Status)) {
        DEBUG ((EFI_D_ERROR,
                "[Fastboot] Failed to toggle RPMB region: %r\n",
                Status));
      } else {
        DEBUG ((EFI_D_WARN,
                "[Fastboot] RPMB region toggled to %a (no reboot)\n",
                NewRegion));
      }
    }
    return;
  case RPMB_CONFIRM_CANCEL:
    ResumeFastbootMenu ();
    DEBUG ((EFI_D_WARN, "[Fastboot] RPMB operation cancelled\n"));
    return;
  case TOGGLE_AVB2_PASSTHROUGH:
    StartAvb2PassthroughToggleFlow ();
    return;
  case TOGGLE_NOAVB_ORANGE:
    StartNoAvbOrangeToggleFlow ();
    return;
  case VB_MODE_CONFIRM_APPLY:
    {
      BOOLEAN TargetEnable = GetPendingVbModeConfirmTarget ();
      DISPLAY_MENU_TYPE MenuType = (DISPLAY_MENU_TYPE)MsgInfo->Info.MenuType;

      if (MenuType == DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH) {
        if (TargetEnable && !IsAvb2ModeDetected ()) {
          ResumeFastbootMenu ();
          DEBUG ((EFI_D_ERROR,
                  "[Fastboot] Refused enabling AVB2 Passthrough: AVB2 not detected\n"));
          return;
        }
        Status = SetAvb2PassthroughEnabled (TargetEnable);
        ResumeFastbootMenu ();
        if (EFI_ERROR (Status)) {
          DEBUG ((EFI_D_ERROR,
                  "[Fastboot] Failed to persist AVB2 Passthrough (%u): %r\n",
                  TargetEnable ? 1U : 0U, Status));
        } else {
          DEBUG ((EFI_D_WARN,
                  "[Fastboot] AVB2 Passthrough set to %u (persistent)\n",
                  TargetEnable ? 1U : 0U));
        }
      } else if (MenuType == DISPLAY_MENU_CONFIRM_NOAVB_ORANGE) {
        if (TargetEnable && !IsNoAvbRealOrangeEligible ()) {
          ResumeFastbootMenu ();
          DEBUG ((EFI_D_ERROR,
                  "[Fastboot] Refused enabling NO_AVB ORANGE: ineligible state\n"));
          return;
        }
        Status = SetNoAvbOrangeModeEnabled (TargetEnable);
        ResumeFastbootMenu ();
        if (EFI_ERROR (Status)) {
          DEBUG ((EFI_D_ERROR,
                  "[Fastboot] Failed to persist NO_AVB ORANGE (%u): %r\n",
                  TargetEnable ? 1U : 0U, Status));
        } else {
          DEBUG ((EFI_D_WARN,
                  "[Fastboot] NO_AVB ORANGE set to %u (persistent)\n",
                  TargetEnable ? 1U : 0U));
        }
      } else {
        ResumeFastbootMenu ();
      }
    }
    return;
  case VB_MODE_CONFIRM_CANCEL:
    ResumeFastbootMenu ();
    DEBUG ((EFI_D_WARN, "[Fastboot] VB mode change cancelled\n"));
    return;
  case LICENSE_TERMS_TOGGLE_LANG:
    {
      UINT8 NewLang = (GetLicenseTermsLanguage () == PABL_UI_LANG_ZH)
                          ? PABL_UI_LANG_EN
                          : PABL_UI_LANG_ZH;
      SetLicenseTermsLanguage (NewLang);
      mWaitForKeyRelease = TRUE;
      RefreshLicenseTermsLanguage (MsgInfo);
    }
    return;
  case LICENSE_TERMS_ACCEPT:
    if (!IsLicenseTermsDelayElapsed ()) {
      mWaitForKeyRelease = TRUE;
      UpdateLicenseTermsCountdown (MsgInfo);
      return;
    }
    SetScreenLogTemporarySuppress (FALSE);
    Status = SetLicenseTermsAccepted (TRUE);
    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR,
              "[Terms] Failed to persist acceptance to misc (%r); staying on terms screen\n",
              Status));
      mWaitForKeyRelease = TRUE;
      ShowLicenseTermsPersistError (MsgInfo);
      return;
    }
    SetLicenseTermsDeclined (FALSE);
    if (IsLicenseTermsLaunchedFromFastboot ()) {
      DisplayFastbootMenu ();
    } else {
      ExitMenuKeysDetection ();
    }
    return;
  case LICENSE_TERMS_DECLINE:
    {
      UINT8 TermsLang = GetLicenseTermsLanguage ();
      SetScreenLogTemporarySuppress (FALSE);
      PablI18nSetLanguage (TermsLang);
      SetLicenseTermsDeclined (TRUE);
      DEBUG ((EFI_D_WARN,
              "[Terms] Declined; stock restore UI inherits lang=%a\n",
              PablI18nGetLangCode (TermsLang)));
      if (IsLicenseTermsLaunchedFromFastboot ()) {
        DisplayFastbootMenu ();
      } else {
        ExitMenuKeysDetection ();
      }
    }
    return;
  case LICENSE_TERMS_CLOSE:
    mWaitForKeyRelease = TRUE;
    SetScreenLogTemporarySuppress (FALSE);
    ResumeFastbootMenu ();
    return;
  case VIEW_LICENSE_TERMS:
    mWaitForKeyRelease = TRUE;
    DisplayLicenseTermsReviewMenu ();
    return;
  case REREAD_LICENSE_TERMS:
    mWaitForKeyRelease = TRUE;
    DisplayLicenseTermsMenu (TRUE);
    return;
  case TOGGLE_UI_LANGUAGE_VOLATILE:
    {
      UINT8 NewLang = (PablI18nGetLanguage () == PABL_UI_LANG_ZH)
                          ? PABL_UI_LANG_EN
                          : PABL_UI_LANG_ZH;
      PablI18nSetLanguage (NewLang);
      mWaitForKeyRelease = TRUE;
      RefreshFastbootMenuLanguage ();
    }
    return;
  case REBOOT_NORMAL:
    RebootDevice (NORMAL_MODE);
    return;
  case REBOOT_RECOVERY:
    RebootToRecoveryCold ();
    return;
  case REBOOT_FASTBOOTD:
    RebootToFastbootD ();
    return;
  case REBOOT_ANDROID:
    RebootToAndroid ();
    return;
  case REBOOT_ESP:
    RebootToEsp ();
    return;
  default:
    break;
  }

  /* Clear the screen */
  gST->ConOut->ClearScreen (gST->ConOut);

  CardType = CheckRootDeviceType ();

  switch (Reason) {
  case RECOVER:
    if (MsgInfo->Info.MenuType == DISPLAY_MENU_UNLOCK ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK_CRITICAL ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_UNLOCK_CRITICAL) {
      ResetDeviceUnlockStatus (MsgInfo->Info.MenuType);
      RebootDevice (RECOVERY_MODE);
    } else {
      RequestBootToRecovery ();
      ExitMenuKeysDetection ();
    }
    break;
  case RESTART:
    if (MsgInfo->Info.MenuType == DISPLAY_MENU_UNLOCK ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_UNLOCK_CRITICAL ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK ||
        MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK_CRITICAL) {
      ResumeFastbootMenu ();
      DEBUG ((EFI_D_WARN,
              "[Fastboot] %a operation cancelled\n",
              (MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK ||
               MsgInfo->Info.MenuType == DISPLAY_MENU_LOCK_CRITICAL)
                  ? "Lock"
                  : "Unlock"));
    } else if (GetPrimaryBootTarget () == POST_ABL_PRIMARY_BOOT_ESP) {
      RequestBootToEsp ();
      ExitMenuKeysDetection ();
    } else if (GetPrimaryBootTarget () == POST_ABL_PRIMARY_BOOT_ANDROID) {
      RequestBootToAndroid ();
      ExitMenuKeysDetection ();
    } else {
      DEBUG ((EFI_D_WARN,
              "[Fastboot] Primary Boot OS is Post-ABL Fastboot; staying in menu\n"));
      DisplayFastbootMenu ();
    }
    break;
  case POWEROFF:
    ShutdownDevice ();
    break;
  case FASTBOOT:
    RebootDevice (FASTBOOT_MODE);
    break;
  case REBOOT_POST_ABL_FASTBOOT:
    RebootToPostAblFastboot ();
    break;
  case REBOOT_EDL:
    RebootDevice (EMERGENCY_DLOAD);
    break;
  case CONTINUE:
    /* Continue boot, no need to detect the keys'status */
    ExitMenuKeysDetection ();
    break;
  case BACK:
    VerifiedBootMenuShowScreen (MsgInfo, MsgInfo->LastMenuType);
    StartTimer = GetTimerCountms ();
    break;
  case FFBM:
    AsciiSPrint (FfbmPageBuffer, sizeof (FfbmPageBuffer), "ffbm-00");
    if (CardType == NAND) {
      Status = GetNandMiscPartiGuid (&Ptype);
    }
    if (Status == EFI_SUCCESS) {
      WriteToPartition (&Ptype, FfbmPageBuffer, sizeof (FfbmPageBuffer));
    }
    RebootDevice (NORMAL_MODE);
    break;
  case QMMI:
    AsciiSPrint (FfbmPageBuffer, sizeof (FfbmPageBuffer), "qmmi");
    if (CardType == NAND) {
      Status = GetNandMiscPartiGuid (&Ptype);
    }
    if (Status == EFI_SUCCESS) {
      WriteToPartition (&Ptype, FfbmPageBuffer, sizeof (FfbmPageBuffer));
    }
    RebootDevice (NORMAL_MODE);
    break;
  case ALTERNATESLOT:
    /* Force to boot from alternate slot */
    Status = HandleActiveSlotUnbootable (TRUE);
    DEBUG ((EFI_D_WARN,
          "Reset unbootable slots failed enter fastboot mode\n"));
    break;
  case BOOT_ESP:
    RequestBootToEsp ();
    ExitMenuKeysDetection ();
    break;
  case BOOT_ANDROID:
    RequestBootToAndroid ();
    ExitMenuKeysDetection ();
    break;
  case ALTERNATE_SLOT:
    SwitchToAlternateSlotAndReboot ();
    break;
  }
}

/* Update select option's background when volume up key is pressed */
STATIC VOID
MenuVolumeUpFunc (OPTION_MENU_INFO *MenuInfo)
{
  EFI_STATUS Status;
  UINT32 OptionItem = 0;
  UINT32 LastIndex = MenuInfo->Info.OptionIndex;
  UINT32 CurentIndex;

  if ((MenuInfo->Info.MenuType == DISPLAY_MENU_FASTBOOT) &&
      (GetFastbootActivePage () == FASTBOOT_MENU_PAGE_LOGS)) {
    ScrollFastbootLogView (-12, FALSE);
    return;
  }

  if (LastIndex == 0 || LastIndex > MenuInfo->Info.OptionNum - 1) {
    CurentIndex = MenuInfo->Info.OptionNum - 1;
  } else {
    CurentIndex = LastIndex - 1;
  }

  MenuInfo->Info.OptionIndex = CurentIndex;
  OptionItem = MenuInfo->Info.OptionItems[CurentIndex];

  if (MenuInfo->Info.MenuType == DISPLAY_MENU_FASTBOOT) {
    Status = UpdateFastbootOptionItem (OptionItem, NULL);
    if (Status != EFI_SUCCESS) {
      DEBUG ((EFI_D_ERROR, "Failed to update fastboot option item\n"));
      return;
    }
  } else if (MenuInfo->Info.MenuType == DISPLAY_MENU_MORE_OPTION) {
    RefreshVerifiedBootOptionSelection (MenuInfo);
  } else {
    RefreshUnlockConfirmSelection (MenuInfo);
  }
}

/* Update select option's background when volume down key is pressed */
STATIC VOID
MenuVolumeDownFunc (OPTION_MENU_INFO *MenuInfo)
{
  EFI_STATUS Status;
  UINT32 OptionItem = 0;
  UINT32 LastIndex = MenuInfo->Info.OptionIndex;
  UINT32 CurentIndex;

  if ((MenuInfo->Info.MenuType == DISPLAY_MENU_FASTBOOT) &&
      (GetFastbootActivePage () == FASTBOOT_MENU_PAGE_LOGS)) {
    ScrollFastbootLogView (12, FALSE);
    return;
  }

  if (LastIndex >= MenuInfo->Info.OptionNum - 1) {
    CurentIndex = 0;
  } else {
    CurentIndex = LastIndex + 1;
  }

  MenuInfo->Info.OptionIndex = CurentIndex;
  OptionItem = MenuInfo->Info.OptionItems[CurentIndex];

  if (MenuInfo->Info.MenuType == DISPLAY_MENU_FASTBOOT) {
    Status = UpdateFastbootOptionItem (OptionItem, NULL);
    if (Status != EFI_SUCCESS) {
      DEBUG ((EFI_D_ERROR, "Failed to update fastboot option item\n"));
      return;
    }
  } else if (MenuInfo->Info.MenuType == DISPLAY_MENU_MORE_OPTION) {
    RefreshVerifiedBootOptionSelection (MenuInfo);
  } else {
    RefreshUnlockConfirmSelection (MenuInfo);
  }
}

/* Update device's status via select option */
STATIC VOID
PowerKeyFunc (OPTION_MENU_INFO *MenuInfo)
{
  int Reason = -1;
  UINT32 OptionIndex = MenuInfo->Info.OptionIndex;
  UINT32 OptionItem = 0;
  STATIC BOOLEAN IsRefresh;

  switch (MenuInfo->Info.MenuType) {
  case DISPLAY_MENU_YELLOW:
  case DISPLAY_MENU_ORANGE:
    if (!IsRefresh) {
      /* If the power key is pressed for the first time:
       * Update the warning message and recalculate the timeout
       */
      StartTimer = GetTimerCountms ();
      VerifiedBootMenuUpdateShowScreen (MenuInfo);
      IsRefresh = TRUE;
    } else {
      Reason = CONTINUE;
    }
    break;
  case DISPLAY_MENU_EIO:
    Reason = CONTINUE;
    break;
  case DISPLAY_MENU_MORE_OPTION:
  case DISPLAY_MENU_UNLOCK:
  case DISPLAY_MENU_UNLOCK_CRITICAL:
  case DISPLAY_MENU_LOCK:
  case DISPLAY_MENU_LOCK_CRITICAL:
  case DISPLAY_MENU_RPMB_RESET_ROLLBACK:
  case DISPLAY_MENU_RPMB_TOGGLE_REGION:
  case DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH:
  case DISPLAY_MENU_CONFIRM_NOAVB_ORANGE:
  case DISPLAY_MENU_LICENSE_TERMS:
  case DISPLAY_MENU_FASTBOOT:
    if (OptionIndex < MenuInfo->Info.OptionNum) {
      OptionItem = MenuInfo->Info.OptionItems[OptionIndex];
      Reason = MenuInfo->Info.MsgInfo[OptionItem].Action;
    }
    break;
  default:
    DEBUG ((EFI_D_ERROR, "Unsupported menu type\n"));
    break;
  }

  if (Reason != -1) {
    UpdateDeviceStatus (MenuInfo, Reason);
  }
}

STATIC PAGES_ACTION MenuPagesAction[] = {
        [DISPLAY_MENU_UNLOCK] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_UNLOCK_CRITICAL] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_LOCK] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_LOCK_CRITICAL] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_YELLOW] =
            {
                NULL, NULL, PowerKeyFunc,
            },
        [DISPLAY_MENU_ORANGE] =
            {
                NULL, NULL, PowerKeyFunc,
            },
        [DISPLAY_MENU_EIO] =
            {
                NULL, NULL, PowerKeyFunc,
            },
        [DISPLAY_MENU_MORE_OPTION] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_FASTBOOT] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_RPMB_RESET_ROLLBACK] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_RPMB_TOGGLE_REGION] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_CONFIRM_AVB2_PASSTHROUGH] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_CONFIRM_NOAVB_ORANGE] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
        [DISPLAY_MENU_LICENSE_TERMS] =
            {
                MenuVolumeUpFunc, MenuVolumeDownFunc, PowerKeyFunc,
            },
};

/* Start key detection timer
 * The timer be signaled once after 50ms from the current time
 */
STATIC VOID
StartKeyDetectTimer ()
{
  EFI_STATUS Status;

  Status = gBS->SetTimer (CallbackKeyDetection, TimerRelative, 500000);
  if (Status != EFI_SUCCESS) {
    DEBUG ((EFI_D_ERROR, "ERROR: Failed to set keys detection Timer: %r\n",
            Status));
    ExitMenuKeysDetection ();
  }
}

/**
  Handle key detection's status
  @param[in] Event      The event of key's detection.
  @param[in] Context    The parameter of key's detection.
  @retval EFI_SUCCESS   The entry point is executed successfully.
  @retval other         Some error occurs when executing this entry point.
 **/
STATIC VOID EFIAPI
MenuKeysHandler (IN EFI_EVENT Event, IN VOID *Context)
{
  UINT64 TimerDiff;
  EFI_STATUS Status = EFI_SUCCESS;
  OPTION_MENU_INFO *MenuInfo = Context;
  UINT32 CurrentKey = SCAN_NULL;
  STATIC UINT32 LastKey = SCAN_NULL;
  STATIC UINT64 KeyPressStartTime;

  if (MenuInfo->Info.MenuType == DISPLAY_MENU_LICENSE_TERMS) {
    UpdateLicenseTermsCountdown (MenuInfo);
  }

  if (MenuInfo->Info.TimeoutTime > 0) {
    TimerDiff = GetTimerCountms () - StartTimer;
    if (TimerDiff > (MenuInfo->Info.TimeoutTime) * 1000) {
      ExitMenuKeysDetection ();
      if ((MenuInfo->Info.MenuType == DISPLAY_MENU_EIO) ||
          ((MenuInfo->Info.MsgInfo->Action == POWEROFF) &&
           ((MenuInfo->Info.MenuType == DISPLAY_MENU_YELLOW) ||
            (MenuInfo->Info.MenuType == DISPLAY_MENU_ORANGE))))
        ShutdownDevice ();
      return;
    }
  }

  Status = GetKeyPress (&CurrentKey);
  if (Status != EFI_SUCCESS && Status != EFI_NOT_READY) {
    DEBUG ((EFI_D_ERROR, "Error reading key status: %r\n", Status));
    goto Exit;
  }

  if (mWaitForKeyRelease) {
    if (CurrentKey == SCAN_NULL) {
      mWaitForKeyRelease = FALSE;
      LastKey = SCAN_NULL;
      KeyPressStartTime = GetTimerCountms ();
    }
    StartKeyDetectTimer ();
    return;
  }

  /* Initialize the key press start time when the key is pressed or released */
  if (LastKey != CurrentKey)
    KeyPressStartTime = GetTimerCountms ();

  /* Check whether there is user key action that needed to do.
   * There is key pressed currently. SCAN_NULL means there is no keystroke
   * data available. Treat SCAN_NULL as a special key.
   * If there is any key pressed above KEY_HOLD_TIME_MS time. Do action
   * If the current key is SCAN_NULL, it means the key is released. if the last
   * key is not NULL then do action or do nothing.
   */
  TimerDiff = GetTimerCountms () - KeyPressStartTime;
  if (TimerDiff > KEY_HOLD_TIME_MS || CurrentKey == SCAN_NULL) {
    switch (LastKey) {
    case SCAN_UP:
      if (MenuPagesAction[MenuInfo->Info.MenuType].Up_Action_Func != NULL)
        MenuPagesAction[MenuInfo->Info.MenuType].Up_Action_Func (MenuInfo);
      break;
    case SCAN_DOWN:
      if (MenuPagesAction[MenuInfo->Info.MenuType].Down_Action_Func != NULL)
        MenuPagesAction[MenuInfo->Info.MenuType].Down_Action_Func (MenuInfo);
      break;
    case SCAN_SUSPEND:
      if (MenuPagesAction[MenuInfo->Info.MenuType].Enter_Action_Func != NULL)
        MenuPagesAction[MenuInfo->Info.MenuType].Enter_Action_Func (MenuInfo);
      break;
    default:
      break;
    }
    if (CurrentKey == SCAN_NULL) {
      mWaitForKeyRelease = FALSE;
    }
    KeyPressStartTime = GetTimerCountms ();
  }

  LastKey = CurrentKey;
  if (CallbackKeyDetection != NULL) {
    StartKeyDetectTimer ();
  }
  return;

Exit:
  ExitMenuKeysDetection ();
  return;
}

/**
  Create a event and timer to detect key's status
  @param[in] mMenuInfo    The option menu info.
  @retval EFI_SUCCESS     The entry point is executed successfully.
  @retval other           Some error occurs when executing this entry point.
 **/
EFI_STATUS EFIAPI
MenuKeysDetectionInit (IN VOID *mMenuInfo)
{
  EFI_STATUS Status = EFI_SUCCESS;
  OPTION_MENU_INFO *MenuInfo = mMenuInfo;

  if (IsEnableDisplayMenuFlagSupported ()) {
    StartTimer = GetTimerCountms ();
    mWaitForKeyRelease = TRUE;

    /* Close the timer and event firstly */
    if (CallbackKeyDetection) {
      gBS->SetTimer (CallbackKeyDetection, TimerCancel, 0);
      gBS->CloseEvent (CallbackKeyDetection);
    }

    /* Create event for handle key status */
    Status =
        gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_CALLBACK,
                          MenuKeysHandler, MenuInfo, &CallbackKeyDetection);
    DEBUG ((EFI_D_VERBOSE, "Create keys detection event: %r\n", Status));

    if (!EFI_ERROR (Status) && CallbackKeyDetection)
      StartKeyDetectTimer ();
  }
  return Status;
}
