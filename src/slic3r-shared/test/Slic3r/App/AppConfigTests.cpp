#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"

#include <catch2/catch_test_macros.hpp>

#include <string>

using Slic3r::App::AccountService;
using Slic3r::Biz::Network::ServiceMode;

TEST_CASE("The two service switches decide the active account service", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    Slic3r::App::AppConfigInteractor interactor;
    app_config.bind(interactor);
    if (!interactor.is_webkit_available()) {
        CHECK(interactor.account_service() == AccountService::None);
        CHECK_FALSE(interactor.is_account_service_enabled());
        CHECK_FALSE(interactor.is_account_usable());
        SKIP("Prusa Account needs WebKit.");
    }

    CHECK(interactor.get<bool>("enable_connect_local"));
    CHECK(interactor.account_service() == AccountService::ConnectLocal);

    interactor.set<bool>("enable_connect_local", false);
    CHECK(interactor.account_service() == AccountService::None);
    CHECK_FALSE(interactor.is_account_service_enabled());
    CHECK_FALSE(interactor.are_both_account_services_enabled());
    CHECK(interactor.service_mode() == ServiceMode::Cloud);

    interactor.set<bool>("enable_prusa_account", true);
    CHECK(interactor.account_service() == AccountService::PrusaAccount);
    CHECK(interactor.is_account_service_enabled());
    CHECK(interactor.is_account_usable());
    CHECK_FALSE(interactor.are_both_account_services_enabled());

    interactor.set<AccountService>("account_service", AccountService::ConnectLocal);
    CHECK(interactor.account_service() == AccountService::PrusaAccount);

    interactor.set<bool>("enable_connect_local", true);
    CHECK(interactor.are_both_account_services_enabled());
    CHECK(interactor.account_service() == AccountService::ConnectLocal);
    CHECK(interactor.service_mode() == ServiceMode::ConnectLocal);

    interactor.set<AccountService>("account_service", AccountService::PrusaAccount);
    CHECK(interactor.account_service() == AccountService::PrusaAccount);
    CHECK(interactor.service_mode() == ServiceMode::Cloud);

    interactor.set<bool>("enable_prusa_account", false);
    CHECK(interactor.account_service() == AccountService::ConnectLocal);
    CHECK(interactor.is_account_service_enabled());

    interactor.set<bool>("enable_connect_local", false);
    CHECK(interactor.account_service() == AccountService::None);
    CHECK_FALSE(interactor.is_account_service_enabled());
}

TEST_CASE("The on-premise service is usable only with a valid server", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    Slic3r::App::AppConfigInteractor interactor;
    app_config.bind(interactor);
    if (!interactor.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }

    interactor.set<bool>("enable_connect_local", true);
    interactor.set<std::string>("connect_local_url", "");
    CHECK(interactor.is_account_service_enabled());
    CHECK_FALSE(interactor.is_account_usable());

    interactor.set<std::string>("connect_local_url", "not a url");
    CHECK_FALSE(interactor.is_account_usable());

    interactor.set<std::string>("connect_local_url", "http://192.168.1.10:8080");
    CHECK(interactor.is_account_usable());
}

TEST_CASE("A config with one account service choice is split into the two switches", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    Slic3r::App::AppConfigInteractor interactor;
    app_config.bind(interactor);
    if (!interactor.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }
    interactor.set<bool>("account_service_migrated", true);

    SECTION("on-premise was chosen")
    {
        interactor.set<AccountService>("account_service", AccountService::ConnectLocal);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(interactor.get<bool>("enable_prusa_account"));
        CHECK(interactor.get<bool>("enable_connect_local"));
        CHECK(interactor.account_service() == AccountService::ConnectLocal);
    }
    SECTION("the Prusa Account was chosen")
    {
        interactor.set<AccountService>("account_service", AccountService::PrusaAccount);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK(interactor.get<bool>("enable_prusa_account"));
        CHECK(interactor.get<bool>("enable_connect_local"));
        CHECK(interactor.account_service() == AccountService::PrusaAccount);
    }
    SECTION("no account was chosen")
    {
        interactor.set<AccountService>("account_service", AccountService::None);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(interactor.get<bool>("enable_prusa_account"));
        CHECK(interactor.account_service() == AccountService::ConnectLocal);
    }

    CHECK(interactor.get<bool>("account_services_split"));
}

TEST_CASE("A released config keeps its account switch and gets on-premise enabled", "[AppConfig]")
{
    Slic3r::App::AppConfig app_config;
    Slic3r::App::AppConfigInteractor interactor;
    app_config.bind(interactor);
    if (!interactor.is_webkit_available()) {
        SKIP("Prusa Account needs WebKit.");
    }

    SECTION("the Prusa Account was off")
    {
        interactor.set<bool>("enable_connect_local", false);
        Slic3r::App::AppConfig::handle_legacy_config(app_config);
        CHECK_FALSE(interactor.get<bool>("enable_prusa_account"));
        CHECK(interactor.get<bool>("enable_connect_local"));
        CHECK(interactor.account_service() == AccountService::ConnectLocal);
        return;
    }

    interactor.set<bool>("enable_prusa_account", true);
    interactor.set<bool>("enable_connect_local", false);
    Slic3r::App::AppConfig::handle_legacy_config(app_config);
    CHECK(interactor.get<bool>("enable_connect_local"));
    CHECK(interactor.account_service() == AccountService::PrusaAccount);

    interactor.set<bool>("enable_connect_local", true);
    interactor.set<AccountService>("account_service", AccountService::ConnectLocal);
    Slic3r::App::AppConfig::handle_legacy_config(app_config);
    CHECK(interactor.account_service() == AccountService::ConnectLocal);
}
