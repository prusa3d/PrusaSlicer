#pragma once
#include "Slic3r/Biz/IConfigBoxSetter.hpp"
#include "Slic3r/Biz/ConfigBoxInteractor.hpp"

#include "Slic3r/App/IAppConfigChangedListener.hpp"

#include <functional>
#include <string>
#include <vector>

#include <optional>

namespace Slic3r::Biz::Network {
enum class ServiceMode;
struct ServerTrust;
} // namespace Slic3r::Biz::Network

namespace Slic3r::App {

class AppConfig;
struct AppSettingsAdvanced;
enum class AccountService;

/**
 * The only access point to the application configuration.
 */
class AppConfigInteractor final :
    public WithListeners<IAppConfigChangedListener>,
    public Biz::IConfigBoxSetter
{
public:
    AppConfigInteractor();

    AppConfigInteractor(AppConfigInteractor&&) = default;

    /* @brief Attaches the config this interactor works with, see AppConfig::bind().
     * @param default_app_config_box The default values the items can be reverted to, see
     * Domain::ConfigItemDef::is_revertable. Must outlive the interactor.
     */
    void bind(
        AppConfig& app_config,
        Domain::ConfigBox& config_box,
        const Domain::ConfigBox* default_app_config_box
    );

    Biz::ConfigBoxInteractor& app_config_cbi();

    template<typename T>
    T get(const std::string_view key) const {
        return m_config_box->items.opt(key).template get<T>();
    }

    template<typename T>
    void set(const std::string_view key, T value) {
        const Domain::ConfigItem& item = m_config_box->items.opt(key);
        Domain::ConfigValue new_value = item.value();
        new_value.set(value);
        set_item_value(item, new_value);
    }

    const Domain::ConfigItemDef& item_def(const std::string& key) const;

    const AppSettingsAdvanced& app_settings_advanced() const;
    AppSettingsAdvanced& app_settings_advanced();

    bool save() const;

    bool is_webkit_available() const;
    bool is_printables_enabled() const;

    /**
     * @brief The active account service: none when neither "enable_prusa_account" nor
     * "enable_connect_local" is on, the enabled one when only one is, and the
     * "account_service" setting when both are.
     */
    AccountService account_service() const;

    bool are_both_account_services_enabled() const;

    /**
     * @brief An account service is enabled (and WebKit is available), whatever its server. The
     * Connect tab and the account button exist exactly then; on-premise without a valid server
     * the tab shows its setup page.
     */
    bool is_account_service_enabled() const;

    /**
     * @brief is_account_service_enabled() and the account has somewhere to sign in: online, or a
     * valid Connect Local server. Only then the account communication runs.
     */
    bool is_account_usable() const;

    /**
     * @brief Connect Local (a Prusa Connect on-premise server) when account_service() is ConnectLocal,
     * else Online.
     */
    Biz::Network::ServiceMode service_mode() const;

    /**
     * @brief Connect Local server URL as entered by the user, the "connect_local_url" setting.
     */
    std::string connect_local_url() const;

    /**
     * @brief The configured Prusa Connect on-premise server, normalized, whatever service is
     * active. nullopt when "connect_local_url" is empty or not a usable URL.
     */
    std::optional<std::string> connect_local_server() const;

    /**
     * @brief Pushes the service mode settings, Connect Local certificate trust included, to
     * Biz::Network::ServiceConfig.
     * The user account must be logged out (disabled) when the mode changes at runtime.
     */
    void apply_service_mode() const;

    /**
     * @brief Trust of the Connect Local server certificate (connect_local_trust*), System when none
     * is stored. Applies to its server_url only, see Biz::Network::ServerTrustStore::apply().
     */
    Biz::Network::ServerTrust connect_local_trust() const;

    bool is_sentry_enabled() const;
    bool is_sentry_available() const;

    /**
     * @brief Records a crash and disables a related configuration option.
     *
     * @param crash_reason Identifier of the detected crash cause.
     * @param disabled_option_key Configuration option to disable to prevent repeated crashes.
     */
    void record_crash(const std::string& crash_reason, const std::string& disabled_option_key);

    /**
     * @brief Resolves a previously recorded crash.
     *
     * Clears or updates the stored crash reason and optionally restores
     * a previously disabled configuration option.
     *
     * @param resolved_crash_reason New crash reason to store.
     *                              If empty, the crash state is cleared.
     * @param restored_option_key   Configuration option to re-enable.
     *                              If empty, no option is restored.
     */
    void resolve_crash(const std::string& resolved_crash_reason = std::string(),
        const std::string& restored_option_key = std::string());

    const Domain::ConfigValue*
    get_override_original_value(const Domain::ConfigItem& item, size_t index = 0) const override;

    /**
     * @brief Makes a service the active one ("account_service"), if it is not. It takes effect
     * when both services are enabled. Listeners switch the account and the Connect tab live.
     */
    void set_account_service(AccountService service);

    void toggle_favorite_param(const std::string& param);
    void toggle_favorite_preset_printer(const std::string& id, const std::string& hw_config_id);

    void set_item_value(
        const Domain::ConfigItem& item,
        const Domain::ConfigValue& value,
        const std::vector<size_t>& indexes = {0}
    ) override;

    void set_item_override(const Domain::ConfigItem& item, bool enable, size_t index = 0) override {
    };

    /**
     * @brief Reverts the item to its default value, if it is revertable and differs from it.
     * The listeners are notified as for any other change.
     */
    void discard_item_changes(const Domain::ConfigItem& item, size_t index = 0) override;

    /** Selects the items has_changes() and discard_all_changes() work with. */
    using ItemFilterFn = std::function<bool(const Domain::ConfigItem&)>;

    /**
     * @brief Whether any revertable item accepted by @p filter differs from its default value.
     * All items are accepted when @p filter is empty.
     */
    bool has_changes(const ItemFilterFn& filter = {}) const;

    /**
     * @brief Reverts all revertable items accepted by @p filter that differ from their default
     * values. All items are accepted when @p filter is empty.
     * @note The items are collected before the first one is reverted, a listener may react to
     * a reverted item by changing the list.
     */
    void discard_all_changes(const ItemFilterFn& filter = {});

private:
    /** @brief The items accepted by @p filter that differ from their default values. */
    std::vector<Biz::ConfigItemContext> find_changed_items(const ItemFilterFn& filter) const;

    AppConfig* m_app_config{nullptr};
    Domain::ConfigBox* m_config_box{nullptr};
    Biz::ConfigBoxInteractor::SetAccessor m_cbi_accessor;
    Biz::ConfigBoxInteractor m_app_config_cbi;
};

} // namespace Slic3r::App
