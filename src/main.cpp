#include "tasknotes/app/AppController.h"
#include "tasknotes/core/Platform.h"

int WINAPI wWinMain(HINSTANCE hInstance,
                    HINSTANCE /*hPrevInstance*/,
                    PWSTR /*pCmdLine*/,
                    int nCmdShow) {
    tasknotes::app::AppController app{};
    return app.Run(hInstance, nCmdShow);
}
