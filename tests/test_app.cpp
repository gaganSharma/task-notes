#include "tasknotes/app/AppController.h"
#include "tasknotes/core/Platform.h"
#include "resource.h"

#include <iostream>
#include <string>

namespace {

int gAppFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gAppFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

} // namespace

int RunAppTests() {
    using namespace tasknotes::app;
    using namespace tasknotes::model;
    gAppFailures = 0;

    UserConfiguration cfg{};
    auto r1 = AppController::ReduceTrayCommand(IDM_TOGGLE_WIDGET, cfg);
    ExpectTrue(r1.configChanged && !cfg.widgetEnabled, "App_ToggleWidgetOff");

    auto r2 = AppController::ReduceTrayCommand(IDM_TOGGLE_LOCK, cfg);
    ExpectTrue(r2.configChanged && !cfg.widgetLocked, "App_ToggleLockOff");

    cfg.widgetPosX = 400;
    cfg.widgetPosY = 300;
    auto r3        = AppController::ReduceTrayCommand(IDM_RESET_WIDGET_POS, cfg);
    ExpectTrue(r3.resetWidgetPos && cfg.widgetPosX == tasknotes::constants::kUnsetWindowCoord,
               "App_ResetWidgetPosition");

    auto r4 = AppController::ReduceTrayCommand(IDM_OPEN_SETTINGS, cfg);
    ExpectTrue(r4.openSettings && !r4.configChanged, "App_OpenSettings");

    auto rNotes = AppController::ReduceTrayCommand(IDM_OPEN_NOTES, cfg);
    ExpectTrue(rNotes.openNotes && !rNotes.configChanged, "App_OpenNotes");

    auto rScratchpad = AppController::ReduceTrayCommand(IDM_OPEN_SCRATCHPAD, cfg);
    ExpectTrue(rScratchpad.openScratchpad && !rScratchpad.configChanged, "App_OpenScratchpad");

    auto rDaily = AppController::ReduceTrayCommand(IDM_OPEN_DAILY, cfg);
    ExpectTrue(rDaily.openDaily && !rDaily.configChanged, "App_OpenDaily");

    auto r5 = AppController::ReduceTrayCommand(IDM_EXIT, cfg);
    ExpectTrue(r5.requestExit, "App_ExitCommand");

    // Live single-instance named mutex mutual exclusion
    const std::wstring mutexName =
        L"Local\\TaskNotes_UnitTest_" + std::to_wstring(GetCurrentProcessId());
    AppController first(mutexName);
    AppController second(mutexName);
    ExpectTrue(first.AcquireSingleInstanceMutex(), "App_FirstInstanceAcquiresMutex");
    ExpectTrue(!second.AcquireSingleInstanceMutex(), "App_SecondInstanceBlocked");
    first.ReleaseSingleInstanceMutex();
    ExpectTrue(second.AcquireSingleInstanceMutex(), "App_SecondAcquiresAfterRelease");
    second.ReleaseSingleInstanceMutex();

    return gAppFailures;
}
