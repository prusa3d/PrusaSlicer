#include "Slic3r/App/AppConfigInteractor.hpp"

#include "Slic3r/App/AppConfig.hpp"
#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/Biz/Network/ServerTrustStore.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"

#include "Slic3r/Assert.hpp"

namespace Slic3r::App {

namespace Network = Biz::Network;

AppConfigInteractor::AppConfigInteractor() : m_app_config_cbi{nullptr, nullptr, m_cbi_accessor} {}

void AppConfigInteractor::bind(
    AppConfig& app_config,
    Domain::ConfigBox& config_box,
    const Domain::ConfigBox* default_app_config_box
)
{
    m_app_config = &app_config;
    m_config_box = &config_box;
    ASSERT(default_app_config_box);
    m_cbi_accessor.set_config_box(&config_box, default_app_config_box);
}

Biz::ConfigBoxInteractor& AppConfigInteractor::app_config_cbi()
{
    return m_app_config_cbi;
}

const Domain::ConfigValue*
AppConfigInteractor::get_override_original_value(const Domain::ConfigItem& item, size_t index) const
{
    return m_app_config_cbi.find(item.name());
}

void AppConfigInteractor::set_item_value(
    const Domain::ConfigItem& item,
    const Domain::ConfigValue& value,
    const std::vector<size_t>& indexes
)
{
    if (item.value() == value) {
        return;
    }
    m_cbi_accessor.set_value(item.name(), value);
    m_app_config->schedule_save();

    invoke_listeners<IAppConfigChangedListener>([&](auto* l)
                                                { l->on_app_config_changed(item.name()); });
}

void AppConfigInteractor::discard_item_changes(const Domain::ConfigItem& item, size_t index)
{
    discard_all_changes([&item](const Domain::ConfigItem& other)
                        { return other.name() == item.name(); });
}

bool AppConfigInteractor::has_changes(const ItemFilterFn& filter) const
{
    return !find_changed_items(filter).empty();
}

void AppConfigInteractor::discard_all_changes(const ItemFilterFn& filter)
{
    for (const Biz::ConfigItemContext& item : find_changed_items(filter)) {
        set_item_value(*item.config_item, item.original_config_item->value());
    }
}

std::vector<Biz::ConfigItemContext>
AppConfigInteractor::find_changed_items(const ItemFilterFn& filter) const
{
    std::vector<Biz::ConfigItemContext> items;
    const std::shared_ptr<const Biz::ConfigBoxObservableList> list =
        m_app_config_cbi.config_box_list().lock();
    for (size_t index = 0; index < list->size(); ++index) {
        const Biz::ConfigItemContext& item = list->at(index);
        if ((!filter || filter(*item.config_item)) && item.is_dirty()) {
            items.push_back(item);
        }
    }
    return items;
}

void AppConfigInteractor::set_account_service(AccountService service)
{
    if (service != AccountService::None) {
        set("account_service", service);
    }
}

void AppConfigInteractor::toggle_favorite_param(const std::string& param)
{
    std::vector<std::string> favorites =
        m_app_config_cbi.find("favorite_params")->get<std::vector<std::string>>();

    if (std::erase(favorites, param) == 0) {
        favorites.push_back(param);
    }
    set("favorite_params", favorites);
}

const Domain::ConfigItemDef& AppConfigInteractor::item_def(const std::string& key) const
{
    return m_config_box->find(key).item->def();
}

const AppSettingsAdvanced& AppConfigInteractor::app_settings_advanced() const
{
    return std::as_const(*m_app_config).app_settings_advanced();
}

AppSettingsAdvanced& AppConfigInteractor::app_settings_advanced()
{
    return m_app_config->app_settings_advanced();
}

bool AppConfigInteractor::save() const
{
    return m_app_config->save();
}

bool AppConfigInteractor::is_webkit_available() const {
#ifdef SLIC3R_HAS_WEBKIT
    return true;
#else
    return false;
#endif
}

bool AppConfigInteractor::is_printables_enabled() const
{
    if (!is_webkit_available()) {
        return false;
    }
    return get<bool>("enable_printables");
}

bool AppConfigInteractor::is_account_service_enabled() const
{
    return is_webkit_available() && account_service() != AccountService::None;
}

AccountService AppConfigInteractor::account_service() const
{
#ifdef SLIC3R_HAS_WEBKIT
    const bool prusa_account = get<bool>("enable_prusa_account");
    const bool connect_local = get<bool>("enable_connect_local");
    if (!prusa_account && !connect_local) {
        return AccountService::None;
    }
    if (!prusa_account) {
        return AccountService::ConnectLocal;
    }
    if (!connect_local) {
        return AccountService::PrusaAccount;
    }
    return get<AccountService>("account_service") == AccountService::ConnectLocal ?
        AccountService::ConnectLocal :
        AccountService::PrusaAccount;
#else
    return AccountService::None;
#endif
}

bool AppConfigInteractor::are_both_account_services_enabled() const
{
#ifdef SLIC3R_HAS_WEBKIT
    return get<bool>("enable_prusa_account") && get<bool>("enable_connect_local");
#else
    return false;
#endif
}

bool AppConfigInteractor::is_account_usable() const
{
    if (!is_account_service_enabled()) {
        return false;
    }
    return service_mode() == Network::ServiceMode::Cloud || connect_local_server().has_value();
}

std::optional<std::string> AppConfigInteractor::connect_local_server() const
{
    return Network::ServiceConfig::normalize_connect_local_server_url(connect_local_url());
}

Network::ServiceMode AppConfigInteractor::service_mode() const
{
    return account_service() == AccountService::ConnectLocal ?
        Network::ServiceMode::ConnectLocal :
        Network::ServiceMode::Cloud;
}

std::string AppConfigInteractor::connect_local_url() const
{
#ifdef SLIC3R_HAS_WEBKIT
    return get<std::string>("connect_local_url");
#else
    return {};
#endif
}

void AppConfigInteractor::apply_service_mode() const
{
    Network::ServiceConfig::instance().set_mode(service_mode(), connect_local_url());
    AppServices::instance().server_trust_store().apply(connect_local_trust());
}

Network::ServerTrust AppConfigInteractor::connect_local_trust() const
{
    Network::ServerTrust trust;
#ifdef SLIC3R_HAS_WEBKIT
    trust.kind       = get<Network::ServerTrustKind>("connect_local_trust");
    trust.server_url = get<std::string>("connect_local_trust_url");
    trust.pin        = get<std::string>("connect_local_trust_pin");
    if (trust.kind == Network::ServerTrustKind::Certificate) {
        trust.pem_path = AppConfig::connect_local_trust_pem_path();
    }
    const bool complete = !trust.server_url.empty()
        && (trust.kind != Network::ServerTrustKind::PinnedKey || trust.pin.starts_with("sha256//"));
    if (!complete) {
        trust = Network::ServerTrust{};
    }
#endif
    return trust;
}

bool AppConfigInteractor::is_sentry_enabled() const
{
    if (!is_sentry_available()) {
        return false;
    }
    return get<bool>("sentry");
}

bool AppConfigInteractor::is_sentry_available() const
{
#ifdef SLIC3R_SENTRY
    return true;
#else
    return false;
#endif
}

void AppConfigInteractor::record_crash(
    const std::string& crash_reason,
    const std::string& disabled_option_key
)
{
    set("crash_reason", crash_reason);
    set(disabled_option_key, false);
    save();
}

void AppConfigInteractor::resolve_crash(const std::string& resolved_crash_reason, const std::string& restored_option_key)
{
    set("crash_reason", resolved_crash_reason);
    if (!restored_option_key.empty()) {
        set(restored_option_key, true);
    }
    save();
}

} // namespace Slic3r::App
