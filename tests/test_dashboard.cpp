#include "tasknotes/core/Platform.h"
#include "tasknotes/ui/DashboardWindow.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {

int gDashFailures = 0;

void ExpectTrue(bool cond, const char* name) {
    if (!cond) {
        std::cerr << "[FAIL] " << name << "\n";
        ++gDashFailures;
    } else {
        std::cout << "[PASS] " << name << "\n";
    }
}

struct DibSurface {
    HDC       dc     = nullptr;
    HBITMAP   bmp    = nullptr;
    HGDIOBJ   oldBmp = nullptr;
    uint32_t* pixels = nullptr;
    int       width  = 0;
    int       height = 0;

    DibSurface(int w, int h) : width(w), height(h) {
        dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h;
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits                  = nullptr;
        bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bmp != nullptr) {
            pixels = static_cast<uint32_t*>(bits);
            oldBmp = SelectObject(dc, bmp);
        }
    }

    ~DibSurface() {
        if (dc != nullptr) {
            if (oldBmp != nullptr) SelectObject(dc, oldBmp);
            if (bmp != nullptr) DeleteObject(bmp);
            DeleteDC(dc);
        }
    }

    COLORREF PixelAt(int x, int y) const noexcept {
        const uint32_t bgra = pixels[y * width + x];
        return RGB((bgra >> 16) & 0xFF, (bgra >> 8) & 0xFF, bgra & 0xFF);
    }
};

} // namespace

int RunDashboardTests() {
    using namespace tasknotes::ui;
    using namespace tasknotes::model;
    using namespace tasknotes::todo;
    gDashFailures = 0;

    // Window rect centering & clamping
    const RECT work{0, 0, 1920, 1040};
    const RECT centered = DashboardWindow::ComputeWindowRect(DashboardBounds{}, work, 96);
    ExpectTrue((centered.right - centered.left) == 680 && (centered.bottom - centered.top) == 520,
               "Dashboard_DefaultSize680x520");
    ExpectTrue(centered.left > 500 && centered.top > 200, "Dashboard_CenteredWhenUnset");

    // Tasks tab layout & hit-testing
    const auto tasksLayout = DashboardWindow::ComputeLayout(680, 520, 96, DashboardTab::Tasks, 0);
    ExpectTrue(tasksLayout.todoEditRect.right > tasksLayout.todoEditRect.left,
               "Dashboard_DirectTodoInputPresent");
    ExpectTrue(tasksLayout.tabSettingsBtn.bottom < tasksLayout.exitBtn.top,
               "Dashboard_SettingsPinnedAboveExit");

    std::vector<TodoItem> items = {
        {10, L"Review Windows 11 desktop notes", false},
        {11, L"Ship v1.0.0", true},
    };
    const auto rows = DashboardWindow::ComputeTodoRows(tasksLayout.todoListRect, items, 0, 96);
    ExpectTrue(rows.size() == 2, "Dashboard_ComputesTodoRows");

    const int delCx = (rows[0].deleteBtn.left + rows[0].deleteBtn.right) / 2;
    const int delCy = (rows[0].deleteBtn.top + rows[0].deleteBtn.bottom) / 2;
    const auto delHit = DashboardWindow::HitTest(delCx, delCy, DashboardTab::Tasks, tasksLayout, rows);
    ExpectTrue(delHit.action == DashboardAction::TodoDeleteItem && delHit.itemId == 10,
               "Dashboard_HitTestDeleteItem");

    // Scrollable Settings tab layout & hit-testing (top and scrolled bottom cards)
    const auto setTop = DashboardWindow::ComputeLayout(680, 520, 96, DashboardTab::Settings, 0);
    ExpectTrue(setTop.settingsTotalHeight > (setTop.settingsViewport.bottom - setTop.settingsViewport.top),
               "Dashboard_SettingsRequiresScrollAtDefaultHeight");

    const int onCx = (setTop.btnEnabledOn.left + setTop.btnEnabledOn.right) / 2;
    const int onCy = (setTop.btnEnabledOn.top + setTop.btnEnabledOn.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(onCx, onCy, DashboardTab::Settings, setTop).action ==
                   DashboardAction::WidgetEnableOn,
               "Dashboard_SettingsHitTestEnableOn");

    const int autoCx = (setTop.btnThemeAuto.left + setTop.btnThemeAuto.right) / 2;
    const int autoCy = (setTop.btnThemeAuto.top + setTop.btnThemeAuto.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(autoCx, autoCy, DashboardTab::Settings, setTop).action ==
                   DashboardAction::WidgetThemeAuto,
               "Dashboard_SettingsHitTestThemeAuto");

    const auto setBottom =
        DashboardWindow::ComputeLayout(680, 520, 96, DashboardTab::Settings, 500);
    const int filtCx = (setBottom.btnFilterAll.left + setBottom.btnFilterAll.right) / 2;
    const int filtCy = (setBottom.btnFilterAll.top + setBottom.btnFilterAll.bottom) / 2;
    ExpectTrue(DashboardWindow::HitTest(filtCx, filtCy, DashboardTab::Settings, setBottom).action ==
                   DashboardAction::WidgetFilterAll,
               "Dashboard_SettingsScrolledHitTestBottomCard");

    // Headless 32-bit DIB rendering verification for Tasks & Settings tabs
    DashboardWindow    dash;
    DashboardViewModel vm{};
    vm.todos       = &items;
    vm.systemTheme = SystemTheme::Dark;
    vm.dpiScale    = 96;

    DibSurface tasksSurf(680, 520);
    ExpectTrue(dash.PaintToDc(tasksSurf.dc, 680, 520, vm), "Dashboard_PaintTasksTabSucceeds");

    vm.config.dashboardTab = DashboardTab::Settings;
    DibSurface settingsSurf(680, 520);
    ExpectTrue(dash.PaintToDc(settingsSurf.dc, 680, 520, vm), "Dashboard_PaintSettingsTabSucceeds");
    const auto pal = DashboardWindow::GetPaletteForTheme(SystemTheme::Dark);
    ExpectTrue(settingsSurf.PixelAt(4, 4) == pal.sidebarBackground,
               "Dashboard_SidebarColorMatchesPalette");

    return gDashFailures;
}
