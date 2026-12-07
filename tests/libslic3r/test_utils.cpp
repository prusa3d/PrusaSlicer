#include <catch2/catch_test_macros.hpp>

#include "libslic3r/libslic3r.h"
#include "libslic3r/miniz_extension.hpp"
#include "libslic3r/Utils.hpp"

SCENARIO("Test fast_round_up()") {
    using namespace Slic3r;

    THEN("fast_round_up<int>(1.5) is 2") {
        REQUIRE(fast_round_up<int>(1.5) == 2);
    }
    THEN("fast_round_up<int>(1.499999999999999) is 1") {
        REQUIRE(fast_round_up<int>(1.499999999999999) == 1);
    }
    THEN("fast_round_up<int>(0.5) is 1") {
        REQUIRE(fast_round_up<int>(0.5) == 1);
    }
    THEN("fast_round_up<int>(0.49999999999999994) is 0") {
        REQUIRE(fast_round_up<int>(0.49999999999999994) == 0);
    }
    THEN("fast_round_up<int>(-0.5) is 0") {
        REQUIRE(fast_round_up<int>(-0.5) == 0);
    }
    THEN("fast_round_up<int>(-0.51) is -1") {
        REQUIRE(fast_round_up<int>(-0.51) == -1);
    }
    THEN("fast_round_up<int>(-0.51) is -1") {
        REQUIRE(fast_round_up<int>(-0.51) == -1);
    }
    THEN("fast_round_up<int>(-1.5) is -1") {
        REQUIRE(fast_round_up<int>(-1.5) == -1);
    }
    THEN("fast_round_up<int>(-1.51) is -2") {
        REQUIRE(fast_round_up<int>(-1.51) == -2);
    }
}

TEST_CASE("stays_inside_destination rejects archive entries escaping the destination", "[Utils]") {
    using Slic3r::stays_inside_destination;
    using boost::filesystem::path;

    CHECK(stays_inside_destination(path("manifest.json")));
    CHECK(stays_inside_destination(path("dir/")));
    CHECK(stays_inside_destination(path("dir/sub/file.ini")));
    CHECK(stays_inside_destination(path("./file.ini")));
    CHECK(stays_inside_destination(path("dir/.../file.ini")));

    CHECK_FALSE(stays_inside_destination(path("")));
    CHECK_FALSE(stays_inside_destination(path("..")));
    CHECK_FALSE(stays_inside_destination(path("../file.ini")));
    CHECK_FALSE(stays_inside_destination(path("dir/../../file.ini")));
    CHECK_FALSE(stays_inside_destination(path("dir/..")));
    CHECK_FALSE(stays_inside_destination(path("/etc/file.ini")));
    CHECK_FALSE(stays_inside_destination(path("//server/share/file.ini")));
#ifdef _WIN32
    CHECK_FALSE(stays_inside_destination(path("..\\file.ini")));
    CHECK_FALSE(stays_inside_destination(path("dir\\..\\..\\file.ini")));
    CHECK_FALSE(stays_inside_destination(path("C:file.ini")));
    CHECK_FALSE(stays_inside_destination(path("C:\\file.ini")));
    CHECK_FALSE(stays_inside_destination(path("\\file.ini")));
#else
    // Backslash and colon are ordinary file name characters on POSIX.
    CHECK(stays_inside_destination(path("..\\file.ini")));
    CHECK(stays_inside_destination(path("C:file.ini")));
#endif
}

TEST_CASE("is_local_path refuses paths whose access may connect to a remote server", "[Utils]") {
    using Slic3r::is_local_path;

    CHECK(is_local_path(""));
    CHECK(is_local_path("model.stl"));
    CHECK(is_local_path("dir/model.stl"));
#ifdef _WIN32
    CHECK(is_local_path("C:\\Users\\user\\model.stl"));
    CHECK(is_local_path("C:/Users/user/model.stl"));
    CHECK(is_local_path("C:model.stl"));
    CHECK(is_local_path("dir\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("//server/share/model.stl"));
    CHECK_FALSE(is_local_path("\\/server/share/model.stl"));
    CHECK_FALSE(is_local_path("\\\\server@SSL\\DavWWWRoot\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\?\\UNC\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("\\\\.\\pipe\\name"));
    CHECK_FALSE(is_local_path("\\??\\UNC\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path(" \\\\server\\share\\model.stl"));
    CHECK_FALSE(is_local_path("\\Users\\user\\model.stl"));
#else
    // Not checked on other platforms.
    CHECK(is_local_path("/home/user/model.stl"));
    CHECK(is_local_path("//server/share/model.stl"));
#endif
}
