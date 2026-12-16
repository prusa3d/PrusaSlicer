#pragma once

#include <string>
#include <vector>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/IMessageDialogProvider.hpp"

namespace Slic3r::App::Mcp {

enum class RecordedMessageKind
{
    Information,
    Warning,
    Error,
    Question
};

/**
 * @brief What the application wanted to tell or ask the user in a dialog.
 */
struct RecordedMessage
{
    RecordedMessageKind kind;
    std::string title;
    std::string text;
};

/**
 * @brief The dialog provider of a tool call, which a loading job calls on the main thread. It only
 * remembers the messages and answers no question, so the code goes on as without a provider.
 */
class RecordingDialogProvider final : public Biz::IMessageDialogProvider
{
public:
    void show_yesno_dialog(
        const std::string& title,
        const std::string& text,
        const YesNoCallback& callback
    ) override;
    void show_rich_yesno_dialog(
        const std::string& title,
        const std::string& text,
        const std::string& check_text,
        const YesNoCallback& callback,
        const CheckBoxCheckedCallback& checked_callback
    ) override;
    void show_yesnocancel_dialog(
        const std::string& title,
        const std::string& text,
        const Button& yes,
        const Button& no,
        const Button& cancel
    ) override;
    void
    show_info_dialog(const std::string& text, const std::string& title, bool is_marked) override;
    void show_warning_dialog(const std::string& text, const std::string& title) override;
    void show_error_dialog(const std::string& text, const std::string& title) override;
    std::optional<Biz::StepLoadDialogResult> show_load_step_dialog(
        const std::string& filename,
        double linear_precision,
        double angle_precision,
        bool multiple
    ) override;

    /**
     * @brief Returns the messages recorded so far and forgets them.
     */
    std::vector<RecordedMessage> take_messages();

private:
    void record(RecordedMessageKind kind, const std::string& title, const std::string& text);

    std::vector<RecordedMessage> m_messages;
};

nlohmann::json messages_to_json(const std::vector<RecordedMessage>& messages);

} // namespace Slic3r::App::Mcp
