#include "RecordingDialogProvider.hpp"

#include <utility>

namespace Slic3r::App::Mcp {

namespace {

std::string_view kind_name(const RecordedMessageKind kind)
{
    switch (kind) {
    case RecordedMessageKind::Information:
        return "information";
    case RecordedMessageKind::Warning:
        return "warning";
    case RecordedMessageKind::Error:
        return "error";
    case RecordedMessageKind::Question:
        break;
    }

    return "question";
}

} // namespace

void RecordingDialogProvider::
    show_yesno_dialog(const std::string& title, const std::string& text, const YesNoCallback&)
{
    record(RecordedMessageKind::Question, title, text);
}

void RecordingDialogProvider::show_rich_yesno_dialog(
    const std::string& title,
    const std::string& text,
    const std::string&,
    const YesNoCallback&,
    const CheckBoxCheckedCallback&
)
{
    record(RecordedMessageKind::Question, title, text);
}

void RecordingDialogProvider::show_yesnocancel_dialog(
    const std::string& title,
    const std::string& text,
    const Button&,
    const Button&,
    const Button&
)
{
    record(RecordedMessageKind::Question, title, text);
}

void
RecordingDialogProvider::show_info_dialog(const std::string& text, const std::string& title, bool)
{
    record(RecordedMessageKind::Information, title, text);
}

void RecordingDialogProvider::show_warning_dialog(const std::string& text, const std::string& title)
{
    record(RecordedMessageKind::Warning, title, text);
}

void RecordingDialogProvider::show_error_dialog(const std::string& text, const std::string& title)
{
    record(RecordedMessageKind::Error, title, text);
}

std::optional<Biz::StepLoadDialogResult> RecordingDialogProvider::show_load_step_dialog(
    const std::string&,
    const double linear_precision,
    const double angle_precision,
    bool
)
{
    // No result would mean that the user cancelled the dialog and the file would be skipped.
    // The same precision as offered keeps the settings of the application as they are.
    return Biz::StepLoadDialogResult{
        .linear_precision = linear_precision,
        .angle_precision  = angle_precision,
        .apply_to_all     = true,
    };
}

std::vector<RecordedMessage> RecordingDialogProvider::take_messages()
{
    return std::exchange(m_messages, {});
}

void RecordingDialogProvider::
    record(const RecordedMessageKind kind, const std::string& title, const std::string& text)
{
    m_messages.push_back(RecordedMessage{.kind = kind, .title = title, .text = text});
}

nlohmann::json messages_to_json(const std::vector<RecordedMessage>& messages)
{
    nlohmann::json listed_messages = nlohmann::json::array();
    for (const RecordedMessage& message : messages) {
        nlohmann::json listed_message = nlohmann::json::object();
        listed_message["kind"]        = kind_name(message.kind);
        listed_message["title"]       = message.title;
        listed_message["text"]        = message.text;
        listed_messages.push_back(std::move(listed_message));
    }

    return listed_messages;
}

} // namespace Slic3r::App::Mcp
