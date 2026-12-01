// Start the IOC in interactive or headless mode.
// Author: Irakli Keshelashvili <i.keshelashvili@gsi.de>

#include <cstdio>
#include <cstring>

#include <epicsEvent.h>
#include <epicsExit.h>
#include <initHooks.h>
#include <iocsh.h>

namespace {

bool running = false;

void onIocRunning(initHookState state)
{
    if (state == initHookAfterIocRunning)
        running = true;
}

}

int main(int argc, char* argv[])
{
    const bool headless = argc == 3 && std::strcmp(argv[1], "-n") == 0;
    if ((!headless && argc != 2) || std::strcmp(argv[argc - 1], "-n") == 0) {
        std::fprintf(stderr, "Usage: %s [-n] STARTUP_FILE\n", argv[0]);
        return 2;
    }

    initHookRegister(onIocRunning);
    if (iocsh(argv[argc - 1]) != 0 || !running) {
        std::fprintf(stderr, "IOC startup did not complete\n");
        return 1;
    }

    if (headless) {
        epicsEvent idle;
        idle.wait();
    } else {
        iocsh(nullptr);
    }
    epicsExit(0);
    return 0;
}
