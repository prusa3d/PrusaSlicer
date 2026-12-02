#include "Slic3r/Biz/AppVersion/AppVersionCheck.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace Slic3r;
using namespace Slic3r::Biz::AppVersion;

TEST_CASE("Highest full release and highest prerelease are kept apart", "[AppVersion]")
{
    const OnlineVersions newest = newest_versions(R"({"releases": [
        {"version": "2.9.6"},
        {"version": "3.0.0-alpha12"},
        {"version": "3.0.0-alpha2"},
        {"version": "2.9.5"},
        {"version": "3.0.0-rc1"}
    ]})");
    REQUIRE(newest.release);
    CHECK(*newest.release == Semver("2.9.6"));
    REQUIRE(newest.prerelease);
    CHECK(*newest.prerelease == Semver("3.0.0-rc1"));
}

TEST_CASE("List with one kind of version leaves the other empty", "[AppVersion]")
{
    const OnlineVersions only_release = newest_versions(R"({"releases": [{"version": "3.0.0"}]})");
    CHECK(only_release.release);
    CHECK(!only_release.prerelease);

    const OnlineVersions only_prerelease = newest_versions(R"({"releases": [{"version": "3.0.0-beta1"}]})");
    CHECK(!only_prerelease.release);
    CHECK(only_prerelease.prerelease);
}

TEST_CASE("Unknown fields of the version file are ignored", "[AppVersion]")
{
    const OnlineVersions newest = newest_versions(R"({
        "format": 2,
        "announcement": {"text": "hello"},
        "releases": [
            {"version": "3.0.0", "url": "https://example.com", "platforms": ["win64"], "size": 1}
        ]
    })");
    REQUIRE(newest.release);
    CHECK(*newest.release == Semver("3.0.0"));
}

TEST_CASE("Invalid releases are skipped", "[AppVersion]")
{
    const OnlineVersions newest = newest_versions(R"({
        "releases": [
            {"version": "garbage"},
            {"version": 4},
            {"version": null},
            {"url": "https://example.com"},
            "5.0.0",
            7,
            null,
            ["6.0.0"],
            {"version": "3.0.0"}
        ]
    })");
    REQUIRE(newest.release);
    CHECK(*newest.release == Semver("3.0.0"));
    CHECK(!newest.prerelease);
}

TEST_CASE("Version file without usable releases has no version", "[AppVersion]")
{
    const auto is_empty = [](const std::string& version_file)
    {
        const OnlineVersions newest = newest_versions(version_file);
        return !newest.release && !newest.prerelease;
    };

    CHECK(is_empty(""));
    CHECK(is_empty("not a json"));
    CHECK(is_empty(R"({"releases": [{"version": "3.0.0"})"));
    CHECK(is_empty("[]"));
    CHECK(is_empty("null"));
    CHECK(is_empty(R"("3.0.0")"));
    CHECK(is_empty("{}"));
    CHECK(is_empty(R"({"releases": []})"));
    CHECK(is_empty(R"({"releases": {"version": "3.0.0"}})"));
    CHECK(is_empty(R"({"releases": "3.0.0"})"));
    CHECK(is_empty(R"({"releases": null})"));
    CHECK(is_empty(R"({"releases": [{"version": "garbage"}]})"));
    CHECK(is_empty(R"({"versions": [{"version": "3.0.0"}]})"));
}

TEST_CASE("Notify only about versions newer than current, notified and skipped", "[AppVersion]")
{
    const Semver current{"2.9.6"};
    const Semver online{"3.0.0-alpha12"};

    CHECK(should_notify(online, current, std::nullopt, ""));
    CHECK(!should_notify(current, current, std::nullopt, ""));
    CHECK(!should_notify(Semver("2.9.5"), current, std::nullopt, ""));

    CHECK(!should_notify(online, current, online, ""));
    CHECK(should_notify(online, current, Semver("3.0.0-alpha11"), ""));

    CHECK(!should_notify(online, current, std::nullopt, "3.0.0-alpha12"));
    CHECK(should_notify(online, current, std::nullopt, "3.0.0-alpha11"));
    CHECK(should_notify(online, current, std::nullopt, "garbage"));
}

TEST_CASE("Newer full release comes before the prerelease", "[AppVersion]")
{
    const OnlineVersions online{Semver("3.0.1"), Semver("3.1.0-alpha1")};
    const Semver current{"3.0.0"};

    const std::optional<OnlineVersion> first = version_to_notify(online, current, {}, "", "");
    REQUIRE(first);
    CHECK(first->version == Semver("3.0.1"));
    CHECK(!first->prerelease);

    const OnlineVersions release_notified{Semver("3.0.1"), std::nullopt};
    CHECK(!version_to_notify(online, current, release_notified, "", ""));
}

TEST_CASE("Prerelease is offered once the full release is skipped or installed", "[AppVersion]")
{
    const OnlineVersions online{Semver("3.0.1"), Semver("3.1.0-alpha1")};

    const std::optional<OnlineVersion> after_skip = version_to_notify(online, Semver("3.0.0"), {}, "3.0.1", "");
    REQUIRE(after_skip);
    CHECK(after_skip->version == Semver("3.1.0-alpha1"));
    CHECK(after_skip->prerelease);

    const std::optional<OnlineVersion> after_install = version_to_notify(online, Semver("3.0.1"), {}, "", "");
    REQUIRE(after_install);
    CHECK(after_install->version == Semver("3.1.0-alpha1"));
}

TEST_CASE("Skipping the prerelease does not hide a full release", "[AppVersion]")
{
    const Semver current{"3.0.0"};
    const OnlineVersions online{Semver("3.0.1"), Semver("3.1.0-alpha1")};

    const std::optional<OnlineVersion> release = version_to_notify(online, current, {}, "", "3.1.0-alpha1");
    REQUIRE(release);
    CHECK(release->version == Semver("3.0.1"));

    CHECK(!version_to_notify(online, current, {}, "3.0.1", "3.1.0-alpha1"));

    const OnlineVersions next_online{Semver("3.0.1"), Semver("3.1.0-alpha2")};
    const std::optional<OnlineVersion> next_prerelease =
        version_to_notify(next_online, current, {}, "3.0.1", "3.1.0-alpha1");
    REQUIRE(next_prerelease);
    CHECK(next_prerelease->version == Semver("3.1.0-alpha2"));
}

TEST_CASE("Prerelease not higher than the listed full release is ignored", "[AppVersion]")
{
    const OnlineVersions online{Semver("3.0.1"), Semver("3.0.1-rc1")};

    CHECK(!version_to_notify(online, Semver("3.0.0"), {}, "3.0.1", ""));
    CHECK(!version_to_notify(online, Semver("3.0.1-beta1"), {}, "3.0.1", ""));
}

TEST_CASE("Prerelease is notified once per run", "[AppVersion]")
{
    const OnlineVersions online{std::nullopt, Semver("3.0.0-alpha16")};
    const Semver current{"3.0.0-alpha15"};

    const std::optional<OnlineVersion> first = version_to_notify(online, current, {}, "", "");
    REQUIRE(first);
    CHECK(first->version == Semver("3.0.0-alpha16"));
    CHECK(first->prerelease);

    const OnlineVersions prerelease_notified{std::nullopt, Semver("3.0.0-alpha16")};
    CHECK(!version_to_notify(online, current, prerelease_notified, "", ""));
}

TEST_CASE("Nothing to notify about without a newer version", "[AppVersion]")
{
    const Semver current{"3.0.1"};

    CHECK(!version_to_notify({}, current, {}, "", ""));
    CHECK(!version_to_notify(OnlineVersions{Semver("3.0.1"), std::nullopt}, current, {}, "", ""));
    CHECK(!version_to_notify(OnlineVersions{Semver("3.0.0"), Semver("3.0.1-rc1")}, current, {}, "", ""));
    CHECK(!version_to_notify(OnlineVersions{std::nullopt, Semver("3.0.1-rc1")}, current, {}, "", ""));
}
