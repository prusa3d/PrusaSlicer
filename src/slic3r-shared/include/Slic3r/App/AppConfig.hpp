#pragma once

#include "Slic3r/Domain/Config.hpp"
#include "Slic3r/App/AppSettingsAdvanced.hpp"

#include <string>
#include "tl/expected.hpp"

namespace Slic3r::App {

/**
 * @brief Which account the app signs in to and whose printers the Connect tab shows.
 */
enum class AccountService
{
    None,
    PrusaAccount,
    ConnectLocal
};

enum class GraphicsQuality
{
    Legacy,
    Low,
    Medium,
    High
};

enum class MouseNavigationScheme
{
    PrusaSlicer,
    Tinkercad,
    Blender,
    SolidWorks,
    Fusion
};

enum class HyperlinkPolicy
{
    Ask,
    AlwaysOpen,
    NeverOpen
};

class AppSettings : public Domain::ConfigBox
{
public:
    AppSettings(const Domain::ConfigDefinitions& defs_appconfig);
};

class AppConfigInteractor;

class AppConfig {
public:
    AppConfig();
    ~AppConfig() { save(); }

    static std::unique_ptr<AppConfig> create_app_config();

    bool save() const;

    /// @brief Saves the config shortly after a change, so that a crash does not lose it.
    void schedule_save();

    /// @brief Makes @p interactor the access point to this config.
    void bind(AppConfigInteractor& interactor);

    const AppSettingsAdvanced& app_settings_advanced() const;
    AppSettingsAdvanced& app_settings_advanced();

    /**
     * @brief Updates app_config item values to current version
     *
     * This is the place where to put all handling of outdated
     * AppConfig values. If you need to update new default
     * value without user, this is the place to put it.
     */
    static void handle_legacy_config(AppConfig& app_config);

    /**
     * @brief The PEM file of AppConfigInteractor::connect_local_trust() in the data directory.
     */
    static std::string connect_local_trust_pem_path();

private:
    const Domain::ConfigDefinitions m_defs_appconfig;
    AppSettings m_app_settings;
    const AppSettings m_default_app_settings;
    AppSettingsAdvanced m_app_settings_advanced;
    std::string m_filename;
    std::shared_ptr<bool> m_scheduled_save_token;

    template<typename T>
    T get(const std::string_view key) const {
        return m_app_settings.items.opt(key).get<T>();
    }

    template<typename T>
    void set(const std::string_view key, T value) {
        m_app_settings.items.opt(key).set(value);
    }

    /**
     * @brief Loads the application configuration from the specified file.
     *
     * If the file is not found, a default AppConfig is returned.
     * If the file is present but cannot be read, an error is returned.
     *
     * @param path The path to the configuration file.
     * @return A tl::expected containing the AppConfig on success, or an error message on failure.
     */
    static tl::expected<std::unique_ptr<AppConfig>, std::string> load_appconfig(
        const std::string& filename
    );
};

} // namespace Slic3r::App
