// PC entry point: runs upstream setup()/loop() unmodified, plus the screen viewer.
#include <Arduino.h>
#include <limits.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "clock12.h"
#include "device.h"
#include "viewer.h"
#include "model.h"

void setup();
void loop();

char **sim_argv;

// $SIM_STATE, else <dir of the binary>/../state (flash image, RTC memory): created on first use.
const char *sim_state_dir() {
    static std::string dir;
    if (dir.empty()) {
        if (const char *e = getenv("SIM_STATE")) dir = e;
        else {
            char p[PATH_MAX];
            ssize_t n = readlink("/proc/self/exe", p, sizeof p - 1);
            p[n > 0 ? n : 0] = 0;
            std::string exe = p;
            dir = exe.substr(0, exe.rfind('/')) + "/../state";
        }
        mkdir(dir.c_str(), 0755);
    }
    return dir.c_str();
}

int main(int, char **argv) {
    sim_argv = argv;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    viewerBegin();
    modelAwakeWithoutHost(true);   // the port's default (patch 0013): a clock with no host stays awake
    clock12Set(true);   // the port's default (the device reads NVS "h12"); the simulator keeps no copy
    setup();
    printf("[sim] up. pair with: claude-clock setup --ip 127.0.0.1:%s\n", getenv("SIM_PORT") ? getenv("SIM_PORT") : "8080");
    std::string shown;
    for (;;) {
        loop();
        viewerPoll();
        std::string code = devicePairShowing(millis()) ? devicePairCode() : "";  // same code the clock draws
        if (code != shown) {
            shown = code;
            if (!code.empty()) printf("[sim] pairing code: %s\n", code.c_str());
        }
        usleep(1000);
    }
}
