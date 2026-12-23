#include <iostream>

#include "app/app_context.hpp"
#include "app/dev_autoplay.hpp"
#include "app/dev_capture.hpp"
#include "app/main_loop.hpp"
#include "app/main_shutdown.hpp"
#include "app/startup.hpp"

int main(int argc, char** argv) {
    std::cout << std::unitbuf;
    std::cerr << std::unitbuf;

    DevCaptureInit(argc, argv);
    DevAutoplayInit(argc, argv);
    AppContext app;
    if (!RunStartup(app)) {
        DoShutdown(app);
        return 1;
    }

    return RunMainLoop(app);
}
