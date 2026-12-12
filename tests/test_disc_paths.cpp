// The paths the game opens and remembers, and the broken one an older version of the port
// wrote down (the folder the game runs in put in front of the device path).

#include "test_framework.h"

#include "gt4r/app/paths.h"

using namespace gt4r;

TEST(disc_paths_repair_a_broken_device_path) {
    // Absolute: a root or a device in front of it.
    CHECK(is_absolute_path("sdmc:/gt4/gt4.iso"));
    CHECK(is_absolute_path("/games/x.iso"));
    CHECK(is_absolute_path("C:\\gt4\\gt4.iso"));
    CHECK(!is_absolute_path("gt4.iso"));
    CHECK(!is_absolute_path(""));

    // The broken one: the device path of it is the path that is there.
    CHECK(repaired_device_path("/sdmc:/gt4/gt4.iso") == "sdmc:/gt4/gt4.iso");
    CHECK(repaired_device_path("sdmc:/gt4/gt4.iso") == "sdmc:/gt4/gt4.iso");

    // The others are left alone.
    CHECK(repaired_device_path("/games/x.iso") == "/games/x.iso");
    CHECK(repaired_device_path("//server/share/x.iso") == "//server/share/x.iso");
    CHECK(repaired_device_path("C:\\gt4\\gt4.iso") == "C:\\gt4\\gt4.iso");
    CHECK(repaired_device_path("gt4.iso") == "gt4.iso");
    CHECK(repaired_device_path("") == "");
}
