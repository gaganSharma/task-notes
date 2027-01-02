#include <iostream>

int RunTodoTests();
int RunDailySchedulerTests();
int RunDailyViewTests();
int RunConfigTests();
int RunDesktopNotesTests();
int RunDashboardTests();
int RunAppTests();
int RunMarkdownTests();
int RunNotesStoreTests();
int RunNotesViewTests();
int RunScratchpadViewTests();
int RunScrollTests();

int main() {
    int failures = 0;
    failures += RunTodoTests();
    failures += RunDailySchedulerTests();
    failures += RunDailyViewTests();
    failures += RunConfigTests();
    failures += RunDesktopNotesTests();
    failures += RunDashboardTests();
    failures += RunAppTests();
    failures += RunMarkdownTests();
    failures += RunNotesStoreTests();
    failures += RunNotesViewTests();
    failures += RunScratchpadViewTests();
    failures += RunScrollTests();

    if (failures == 0) {
        std::cout << "All TaskNotes tests passed.\n";
        return 0;
    }

    std::cerr << failures << " test(s) failed.\n";
    return 1;
}
