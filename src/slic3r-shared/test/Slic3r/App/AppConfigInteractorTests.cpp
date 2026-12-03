#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <vector>

using Slic3r::App::AppConfig;
using Slic3r::App::AppConfigInteractor;
using Slic3r::Domain::ConfigItem;

namespace {

struct RecordingListener : IAppConfigChangedListener
{
    void on_app_config_changed(const std::string& key) override { changed_keys.push_back(key); }

    std::vector<std::string> changed_keys;
};

struct InteractorFixture
{
    InteractorFixture()
    {
        app_config.bind(interactor);
        interactor.add_listener<IAppConfigChangedListener>(&listener);
    }
    ~InteractorFixture() { interactor.remove_listener<IAppConfigChangedListener>(&listener); }

    const ConfigItem* find_item(const std::string& key)
    {
        const auto list = interactor.app_config_cbi().config_box_list().lock();
        for (size_t index = 0; index < list->size(); ++index) {
            if (list->at(index).name == key) {
                return list->at(index).config_item;
            }
        }
        return nullptr;
    }

    const ConfigItem& item(const std::string& key) { return *find_item(key); }

    bool is_dirty(const std::string& key)
    {
        return interactor.app_config_cbi().config_box_list().lock()->is_dirty(key);
    }

    bool is_any_dirty() { return interactor.app_config_cbi().config_box_list().lock()->is_dirty(); }

    AppConfig app_config;
    AppConfigInteractor interactor;
    RecordingListener listener;
};

} // namespace

TEST_CASE_METHOD(
    InteractorFixture,
    "A preference changed from its default can be reverted",
    "[AppConfigInteractor]"
)
{
    REQUIRE(interactor.get<bool>("show_splash_screen"));
    REQUIRE_FALSE(is_any_dirty());

    interactor.set<bool>("show_splash_screen", false);
    CHECK(is_dirty("show_splash_screen"));
    CHECK(is_any_dirty());

    listener.changed_keys.clear();
    interactor.discard_item_changes(item("show_splash_screen"));

    CHECK(interactor.get<bool>("show_splash_screen"));
    CHECK_FALSE(is_any_dirty());
    CHECK(listener.changed_keys == std::vector<std::string>{"show_splash_screen"});
}

TEST_CASE_METHOD(
    InteractorFixture,
    "A preference with its default value is not reverted",
    "[AppConfigInteractor]"
)
{
    interactor.discard_item_changes(item("show_splash_screen"));

    CHECK(interactor.get<bool>("show_splash_screen"));
    CHECK(listener.changed_keys.empty());
}

TEST_CASE_METHOD(
    InteractorFixture,
    "Online services preferences are never reverted",
    "[AppConfigInteractor]"
)
{
    for (const std::string key :
         {"enable_prusa_account",
          "enable_connect_local",
          "account_service",
          "enable_preset_update",
          "open_hyperlink_policy",
          "translation_language"}) {
        INFO(key);
        CHECK_FALSE(item(key).def().is_revertable);
    }
    for (const std::string key : {"enable_printables", "sentry"}) {
        INFO(key);
        if (const ConfigItem* found = find_item(key)) {
            CHECK_FALSE(found->def().is_revertable);
        }
    }
    CHECK(item("show_splash_screen").def().is_revertable);

    interactor.set<bool>("enable_preset_update", true);
    CHECK_FALSE(is_dirty("enable_preset_update"));
    CHECK_FALSE(is_any_dirty());

    interactor.discard_item_changes(item("enable_preset_update"));
    interactor.discard_all_changes();
    CHECK(interactor.get<bool>("enable_preset_update"));
}

TEST_CASE_METHOD(
    InteractorFixture,
    "Reverting all changes reverts only the revertable preferences",
    "[AppConfigInteractor]"
)
{
    interactor.set<bool>("show_splash_screen", false);
    interactor.set<bool>("restore_win_position", false);
    interactor.set<bool>("enable_preset_update", true);
    REQUIRE(is_any_dirty());

    listener.changed_keys.clear();
    interactor.discard_all_changes();

    CHECK(interactor.get<bool>("show_splash_screen"));
    CHECK(interactor.get<bool>("restore_win_position"));
    CHECK(interactor.get<bool>("enable_preset_update"));
    CHECK_FALSE(is_any_dirty());
    CHECK(listener.changed_keys.size() == 2);
}

TEST_CASE_METHOD(
    InteractorFixture,
    "Only the preferences accepted by the filter are checked and reverted",
    "[AppConfigInteractor]"
)
{
    const auto only_splash_screen = [](const ConfigItem& item)
    { return item.name() == "show_splash_screen"; };

    CHECK_FALSE(interactor.has_changes());

    interactor.set<bool>("restore_win_position", false);
    CHECK(interactor.has_changes());
    CHECK_FALSE(interactor.has_changes(only_splash_screen));

    interactor.set<bool>("show_splash_screen", false);
    CHECK(interactor.has_changes(only_splash_screen));

    interactor.discard_all_changes(only_splash_screen);
    CHECK(interactor.get<bool>("show_splash_screen"));
    CHECK_FALSE(interactor.get<bool>("restore_win_position"));
    CHECK_FALSE(interactor.has_changes(only_splash_screen));
    CHECK(interactor.has_changes());
}

TEST_CASE_METHOD(
    InteractorFixture,
    "The preferences revert button tells it reverts to the default value",
    "[AppConfigInteractor]"
)
{
    CHECK(interactor.revert_item_tooltip() == "Revert to the default value");
}
