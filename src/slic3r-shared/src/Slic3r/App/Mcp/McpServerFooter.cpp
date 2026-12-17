#include "Slic3r/App/Mcp/McpServerFooter.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <imgui.h>

#include "Slic3r/App/Mcp/McpClientConfiguration.hpp"
#include "Slic3r/App/Mcp/McpServerStatusText.hpp"
#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Platform/PlatformServices.hpp"

namespace Slic3r::App::Mcp {

namespace {

using Yoga::operator""_fpx;

/// As wide as the labels of the settings in the rows above.
constexpr float label_width = 175.f;

/// As high as the rows of the settings above.
constexpr float row_height = 40.f;

/// The gap between the rows and between the parts of a row, as in the rows of the settings above.
constexpr float row_gap = 5.f;

/// As wide as the widest lists of the settings above.
constexpr Yoga::Unit agent_list_width = 200_fpx;

/// Wide enough for the label Copied and the same for all Copy buttons, so that they line up.
constexpr Yoga::Unit copy_button_width = 80_fpx;

/// How long a Copy button shows that it copied.
constexpr std::chrono::milliseconds copied_label_duration{2'000};

/**
 * @brief An item of the list of AI agents next to the button that copies their configuration.
 */
struct McpClientListEntry
{
    McpClient client;
    /// The name of the agent. Names of products are not translated.
    std::string_view label;
};

constexpr std::array mcp_client_list_entries{
    McpClientListEntry{McpClient::ClaudeCode, "Claude Code"},
    McpClientListEntry{McpClient::Codex, "Codex"},
    McpClientListEntry{McpClient::Antigravity, "Antigravity"},
    McpClientListEntry{McpClient::GeminiCli, "Gemini CLI"},
};

/**
 * @brief Returns the AI agent at the index of the list.
 */
McpClient mcp_client_at(const int list_index)
{
    return mcp_client_list_entries.at(static_cast<std::size_t>(list_index)).client;
}

/**
 * @brief Adds a row with the label on the left, sized as the rows of the settings above.
 */
Yoga::Item*
add_row(Yoga::Item& footer, const std::string& label_text, const std::string& object_name)
{
    Yoga::Item* row = footer.emplace_back<Yoga::Item>();
    row->set_object_name(object_name);
    row->set_gap(row_gap);
    row->set_align_items(YGAlignCenter);

    Yoga::Text* label = row->emplace_back<Yoga::Text>(label_text);
    label->set_width(label_width);
    label->set_height(row_height);
    label->set_align({Yoga::AlignH::Left, Yoga::AlignV::Center});
    label->set_wrap_mode(Yoga::Text::WrapMode::WrapElide);
    return row;
}

/**
 * @brief Adds the text that takes the rest of the row next to the label.
 */
Yoga::Text* add_value_text(Yoga::Item& row, const std::string& object_name)
{
    Yoga::Text* value_text = row.emplace_back<Yoga::Text>(std::string{});
    value_text->set_object_name(object_name);
    value_text->set_wrap_mode(Yoga::Text::WrapMode::Wrap);
    value_text->set_flex_grow(1.f);
    return value_text;
}

/**
 * @brief Adds a button that keeps its width when the text next to it is long.
 */
Yoga::LayoutButton*
add_button(Yoga::Item& row, const std::string& label_text, const std::string& object_name)
{
    Yoga::LayoutButton* button = row.emplace_back<Yoga::LayoutButton>(label_text);
    button->set_object_name(object_name);
    button->set_flex_shrink(0.f);
    return button;
}

/**
 * @brief Returns the label of a Copy button while it does not show that it copied.
 */
std::string make_copy_label()
{
    // TRN Button in the Preferences. It copies a value of the MCP server for AI agents.
    return Biz::_u8L("Copy");
}

/**
 * @brief Adds a Copy button, which keeps its width while it shows that it copied.
 */
Yoga::LayoutButton* add_copy_button(Yoga::Item& row, const std::string& object_name)
{
    Yoga::LayoutButton* copy_button = add_button(row, make_copy_label(), object_name);
    copy_button->set_width(copy_button_width);
    copy_button->set_justify_content(YGJustifyCenter);
    return copy_button;
}

} // namespace

McpServerFooter::McpServerFooter(McpServerStatusModel& status_model) :
    m_status_model(status_model),
    m_status_listener_scope(status_model, *this)
{
    set_object_name("McpServerFooter");
    set_orientation(Yoga::Orientation::Vertical);
    set_gap(row_gap);

    add_key_row();
    add_status_row();
    add_address_row();
    add_agent_configuration_row();

    on_mcp_server_status_changed(m_status_model.status());
}

void McpServerFooter::on_mcp_server_status_changed(const McpServerStatus& status)
{
    const bool is_running = status.state == McpServerState::Running;

    m_key_row->set_visible(
        (is_running && status.is_key_required) || status.failure == McpServerFailure::KeyUnavailable
    );
    m_key_text->set_text(make_mcp_server_key_text(status));
    const Platform::Color key_text_color = status.key.empty() || status.is_new_key_not_saved ?
        Platform::Color::Warning :
        Platform::Color::Text;
    m_key_text->set_text_color(m_theme->color_imgui(key_text_color));
    m_copy_key_button->set_visible(!status.key.empty());
    m_retry_button->set_visible(status.failure == McpServerFailure::KeyUnavailable);

    m_status_text->set_text(make_mcp_server_status_text(status));
    const bool is_running_without_key = is_running && !status.is_key_required;
    const Platform::Color status_text_color =
        status.state == McpServerState::Failed || is_running_without_key ?
        Platform::Color::Warning :
        Platform::Color::Text;
    m_status_text->set_text_color(m_theme->color_imgui(status_text_color));

    m_address_row->set_visible(is_running);
    m_address_text->set_text(status.url);
    m_agent_configuration_row->set_visible(is_running);
}

void McpServerFooter::add_key_row()
{
    // TRN Label of a row in the Preferences. AI agents send this key to the MCP server.
    m_key_row  = add_row(*this, Biz::_u8L("API key"), "McpServerKeyRow");
    m_key_text = add_value_text(*m_key_row, "McpServerKeyText");

    // TRN Button in the Preferences. It loads the API key of the MCP server again and starts it.
    m_retry_button = add_button(*m_key_row, Biz::_u8L("Retry"), "RetryKeyButton");
    m_retry_button->callbacks().action = [this]() { m_status_model.request_key_retry(); };

    Yoga::LayoutButton* generate_key_button =
        // TRN Button in the Preferences. It replaces the API key of the MCP server at once.
        add_button(*m_key_row, Biz::_u8L("Generate new"), "GenerateNewKeyButton");
    generate_key_button->set_tooltip(
        // TRN Tooltip of a button in the Preferences that replaces the API key of the MCP server.
        Biz::_u8L("A new key disconnects every configured AI agent.")
    );
    generate_key_button->callbacks().action = [this]() { m_status_model.request_new_key(); };

    m_copy_key_button                     = add_copy_button(*m_key_row, "CopyKeyButton");
    m_copy_key_button->callbacks().action = [this]()
    { copy_to_clipboard(*m_copy_key_button, m_status_model.status().key); };
}

void McpServerFooter::add_status_row()
{
    // TRN Label of a row in the Preferences. The row shows the state of the MCP server.
    Yoga::Item* status_row = add_row(*this, Biz::_u8L("Status"), "McpServerStatusRow");
    m_status_text          = add_value_text(*status_row, "McpServerStatusText");
}

void McpServerFooter::add_address_row()
{
    // TRN Label of a row in the Preferences. AI agents connect to this address of the MCP server.
    m_address_row  = add_row(*this, Biz::_u8L("Address"), "McpServerAddressRow");
    m_address_text = add_value_text(*m_address_row, "McpServerAddressText");

    m_copy_address_button = add_copy_button(*m_address_row, "CopyAddressButton");
    m_copy_address_button->callbacks().action = [this]()
    { copy_to_clipboard(*m_copy_address_button, m_status_model.status().url); };
}

void McpServerFooter::add_agent_configuration_row()
{
    m_agent_configuration_row = add_row(
        *this,
        // TRN Label of a row in the Preferences. The row copies a ready configuration of the MCP
        // server for an AI agent.
        Biz::_u8L("AI agent configuration"),
        "McpServerAgentConfigurationRow"
    );

    std::vector<std::string> agent_names;
    for (const McpClientListEntry& client_entry : mcp_client_list_entries) {
        agent_names.emplace_back(client_entry.label);
    }

    Yoga::ComboBox* agent_list = m_agent_configuration_row->emplace_back<
        Yoga::ComboBox>(std::move(agent_names), "AgentConfigurationList");
    agent_list->set_width(agent_list_width);
    agent_list->set_flex_shrink(0.f);

    Yoga::Item* copy_button_spacer = m_agent_configuration_row->emplace_back<Yoga::Item>();
    copy_button_spacer->set_flex_grow(1.f);

    m_copy_configuration_button =
        add_copy_button(*m_agent_configuration_row, "CopyConfigurationButton");
    m_copy_configuration_button->set_tooltip(
        make_mcp_client_configuration_hint(mcp_client_at(agent_list->current_index()))
    );
    agent_list->callbacks().selection_changed = [this](const int selected_index)
    {
        m_copy_configuration_button->set_tooltip(
            make_mcp_client_configuration_hint(mcp_client_at(selected_index))
        );
    };
    m_copy_configuration_button->callbacks().action = [this, agent_list]()
    {
        const McpServerStatus& status = m_status_model.status();
        const std::optional<std::string_view> key =
            status.is_key_required ? std::optional<std::string_view>(status.key) : std::nullopt;
        copy_to_clipboard(
            *m_copy_configuration_button,
            make_mcp_client_configuration(
                mcp_client_at(agent_list->current_index()),
                status.url,
                key
            )
        );
    };
}

void McpServerFooter::copy_to_clipboard(Yoga::LayoutButton& copy_button, const std::string& text)
{
    ImGui::SetClipboardText(text.c_str());

    show_copy_labels();
    // TRN Label of a Copy button in the Preferences for two seconds after it copied a text.
    copy_button.set_label(Biz::_u8L("Copied"));

    const std::uint64_t copied_label_generation = ++m_copied_label_generation;
    Biz::Platform::PlatformServices::instance().timer_queue().set_timer(
        copied_label_duration,
        [this, copied_label_generation, footer_alive = m_lifetime.token()]()
        {
            if (footer_alive.expired() || copied_label_generation != m_copied_label_generation) {
                return;
            }

            show_copy_labels();
            Biz::Platform::PlatformServices::instance().render_request_handler().request_render();
        }
    );
}

void McpServerFooter::show_copy_labels()
{
    for (Yoga::LayoutButton* copy_button :
         {m_copy_key_button, m_copy_address_button, m_copy_configuration_button})
    {
        copy_button->set_label(make_copy_label());
    }
}

} // namespace Slic3r::App::Mcp
