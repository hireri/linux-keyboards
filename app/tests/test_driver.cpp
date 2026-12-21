// Smoke test for the driver: lists interfaces, prints whichever transport is present.
// Build: g++ -std=c++17 -Isrc tests/test_driver.cpp src/driver.cpp $(pkg-config --cflags --libs hidapi-hidraw) -o t_drv
#include "driver.h"
#include <cstdio>

int main() {
    for (auto &i : g70::hid::list())
        std::printf("%-10s page=%04x usage=%04x if=%d in=%d out=%d feat=%d %s [%s]\n",
                    i.node.c_str(), i.usagePage, i.usage, i.iface, i.inBytes, i.outBytes, i.featBytes,
                    i.name.c_str(), i.product.c_str());
    auto w = g70::Wired::open();
    if (w) { w->connect(); std::printf("wired: START acknowledged\n"); }
    else std::printf("wired: not on cable\n");
    auto d = g70::Dongle::open();
    if (d) { auto b = d->battery(); std::printf("dongle battery: %s\n", b ? std::to_string(*b).c_str() : "no pong"); }
    else std::printf("dongle: none\n");
    std::printf("layout %zu keys, %zu effects\n", g70::layout().size(), g70::effects().size());
    return 0;
}
