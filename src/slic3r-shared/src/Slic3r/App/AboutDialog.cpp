#include "Slic3r/App/AboutDialog.hpp"

#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/AuthorsMarkdown.hpp"
#include "Slic3r/App/LibraryCopyrights.hpp"
#include "Slic3r/App/ModalDialog.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/OpenBrowser.hpp"
#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/InputText.hpp"
#include "Slic3r/App/Yoga/LayoutButton.hpp"
#include "Slic3r/App/Yoga/ScrollArea.hpp"
#include "Slic3r/App/Yoga/Separator.hpp"
#include "Slic3r/App/Yoga/StackLayout.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
// InputText needs the complete Validator to destroy it
#include "Slic3r/App/Yoga/Validator.hpp"

#include "Slic3r/Biz/I18N.hpp"

#include "Slic3r/Platform.hpp"
#include "Slic3r/Version.hpp"

#include <fmt/format.h>
#include <imgui.h>
// ImGuiInputTextFlags_Multiline, ImTextCharFromUtf8
#include <imgui_internal.h>

#include <algorithm>
#include <iterator>
#include <string_view>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

namespace {

// Size of the dialog when it opens
constexpr Unit DIALOG_WIDTH{560, Unit::Type::FigmaPixel};
constexpr Unit DIALOG_HEIGHT{680, Unit::Type::FigmaPixel};
// The dialog cannot be resized below its opening width and this height
constexpr Unit DIALOG_MIN_HEIGHT{480, Unit::Type::FigmaPixel};
// Distance of the page content from the padded content of the dialog
constexpr Unit PAGE_INSET{14, Unit::Type::FigmaPixel};
constexpr Unit LOGO_SIZE{96, Unit::Type::FigmaPixel};
constexpr Unit TITLE_FONT_SIZE{33, Unit::Type::FigmaPixel};
// Font size of the less important texts, relative to the font size of the application
constexpr Unit SMALL_FONT_SIZE{0.9f, Unit::Type::Rem};
constexpr Unit INTRODUCTION_FONT_SIZE{1.1f, Unit::Type::Rem};
constexpr Unit BUTTON_HEIGHT{32, Unit::Type::FigmaPixel};
constexpr Unit BUTTON_MIN_WIDTH{110, Unit::Type::FigmaPixel};
constexpr Unit COPY_ICON_SIZE{14, Unit::Type::FigmaPixel};

// The tabs of the dialog in the order of the pages of the stack layout
constexpr size_t ABOUT_TAB{0};

constexpr const char* ARCHITECTURE =
#if defined(_M_ARM64) || defined(__aarch64__)
    "arm64";
#elif defined(_M_X64) || defined(__x86_64__)
    "x64";
#else
    "unknown";
#endif

// "\xC2\xA9" is the UTF-8 encoded copyright sign.
// The text is followed by the name of the company, which is shown as a link.
constexpr const char* COPYRIGHT_PRUSA_YEARS = "\xC2\xA9 2016-" SLIC3R_COPYRIGHT_YEAR " ";

constexpr std::string_view TITLE_ACCENT_WORD = "Slicer";

constexpr const char* PRUSA_RESEARCH = "Prusa Research";
constexpr const char* PRUSA_RESEARCH_URL = "https://www.prusa3d.com";

constexpr const char* LICENSE_NAME = "GNU AGPL v3";
constexpr const char* LICENSE_URL = "https://github.com/prusa3d/PrusaSlicer/blob/master/LICENSE";
// Position of the license link in the translated text
constexpr std::string_view LICENSE_PLACEHOLDER = "{1}";

// "\xE2\x80\xA2" is the UTF-8 encoded bullet
constexpr std::string_view LIST_BULLET = "\xE2\x80\xA2 ";

std::string system_info()
{
    return fmt::format("{} ({})", Slic3r::platform_to_string(Slic3r::platform()), ARCHITECTURE);
}

std::string version_info()
{
    return fmt::format(
        "{} {}\nBuild: {}\nSystem: {}",
        SLIC3R_APP_NAME,
        SLIC3R_VERSION,
        SLIC3R_BUILD_ID,
        system_info()
    );
}

// Converts the subset of Markdown used by AUTHORS.md to a plain text: a heading loses its marks
// and follows an empty line, list items become bulleted lines and the other lines are kept.
std::string authors_plain_text(std::string_view markdown)
{
    std::string text;
    bool blank_line_pending = false;
    bool heading_precedes   = false;

    while (!markdown.empty()) {
        const size_t line_end = markdown.find('\n');
        std::string_view line = markdown.substr(0, line_end);
        markdown.remove_prefix(line_end == std::string_view::npos ? markdown.size() : line_end + 1);

        const size_t last_char = line.find_last_not_of(" \t\r");
        line = line.substr(0, last_char == std::string_view::npos ? 0 : last_char + 1);

        if (line.empty()) {
            blank_line_pending = true;
            continue;
        }

        const bool heading = line.starts_with('#');
        if (!text.empty()) {
            // The text of a section starts right below its heading
            const bool empty_line = heading || (blank_line_pending && !heading_precedes);
            text += empty_line ? "\n\n" : "\n";
        }
        blank_line_pending = false;
        heading_precedes   = heading;

        if (heading) {
            line.remove_prefix(std::min(line.find_first_not_of("# "), line.size()));
        } else if (line.starts_with("- ")) {
            line.remove_prefix(2);
            text += LIST_BULLET;
        }
        text += line;
    }

    return text;
}

// Closing punctuation of Chinese and Japanese, which does not start a line: the ideographic
// comma and full stop, the closing brackets and the full-width forms of "!),.:;?"
constexpr unsigned int CLOSING_PUNCTUATION[]{
    0x3001, 0x3002, 0x3009, 0x300B, 0x300D, 0x300F, 0x3011,
    0xFF01, 0xFF09, 0xFF0C, 0xFF0E, 0xFF1A, 0xFF1B, 0xFF1F,
};

// Chinese and Japanese are written without spaces between words, a line may end behind every
// character of their blocks: CJK radicals up to Yi, compatibility ideographs, full-width forms
bool is_ideograph(unsigned int code_point)
{
    return (code_point >= 0x2E80 && code_point <= 0xA4CF) ||
        (code_point >= 0xF900 && code_point <= 0xFAFF) ||
        (code_point >= 0xFF00 && code_point <= 0xFFEF);
}

// Splits a text into the pieces which a wrapping row may put on separate lines. The text breaks
// at its spaces, a piece keeps the space which follows it. Chinese and Japanese texts also
// break around every ideograph, which keeps its closing punctuation.
std::vector<std::string> wrappable_pieces(std::string_view text)
{
    std::vector<std::string> pieces;
    std::string piece;
    bool ideograph_precedes = false;

    const auto finish_piece = [&pieces, &piece]()
    {
        if (!piece.empty()) {
            pieces.push_back(piece);
            piece.clear();
        }
    };

    const char* const text_end = text.data() + text.size();
    for (const char* character = text.data(); character < text_end;) {
        unsigned int code_point = 0;
        // An invalid byte is taken as a character, so the loop always moves forward
        const int length = std::max(ImTextCharFromUtf8(&code_point, character, text_end), 1);
        const std::string_view encoded{character, static_cast<size_t>(length)};
        character += length;

        if (code_point == ' ') {
            if (!piece.empty()) {
                piece += ' ';
            }
            finish_piece();
            ideograph_precedes = false;
            continue;
        }

        const bool ideograph = is_ideograph(code_point);
        const bool closing_punctuation = std::ranges::find(CLOSING_PUNCTUATION, code_point) !=
            std::end(CLOSING_PUNCTUATION);
        if ((ideograph || ideograph_precedes) && !closing_punctuation) {
            finish_piece();
        }
        piece += encoded;
        ideograph_precedes = ideograph;
    }
    finish_piece();

    return pieces;
}

} // namespace

AboutDialog::AboutDialog(Navigator& navigator) :
    Dialog(
        {
            // TRN About dialog. Title of the tab with the application version and its authors.
            Biz::_u8L("About PrusaSlicer"),
            // TRN About dialog. Title of the tab with the copyrights of the used libraries.
            Biz::_u8L("Third-party libraries"),
        },
        "AboutDialog"
    ),
    m_navigator(navigator),
    m_app_config_changed_listener_scope(AppServices::instance().app_config_interactor(), *this)
{
    set_resizable(true);

    content_item()->set_modal(true);
    set_implicit_size(DIALOG_WIDTH, DIALOG_HEIGHT);
    content_item()->set_min_width(DIALOG_WIDTH);
    content_item()->set_min_height(DIALOG_MIN_HEIGHT);

    content()->set_orientation(Orientation::Vertical);
    content()->set_align_items(YGAlignStretch);
    content()->set_flex_grow(1);

    // The pages follow the order of the tabs
    m_stack_layout = content()->emplace_back<StackLayout>();
    m_stack_layout->set_orientation(Orientation::Vertical);
    m_stack_layout->set_align_items(YGAlignStretch);
    m_stack_layout->set_flex_grow(1);

    build_about_page();
    build_libraries_page();
    build_footer();
    update_links_enabled();

    callbacks().opened = [this]()
    {
        set_current_tab(ABOUT_TAB);
        m_libraries_scroll_area->scroll_at_item(m_libraries_introduction);
    };
}

void AboutDialog::on_app_config_changed(const std::string& key)
{
    if (key == "open_hyperlink_policy") {
        update_links_enabled();
    }
}

void AboutDialog::on_tab_selected(int current_index)
{
    m_stack_layout->set_current_index(current_index);
}

void AboutDialog::close_action()
{
    m_navigator.set_modal_dialog(ModalDialog::None);
}

void AboutDialog::build_about_page()
{
    m_about_page = m_stack_layout->emplace_back<Item>();
    m_about_page->set_object_name("AboutPage");
    m_about_page->set_orientation(Orientation::Vertical);
    m_about_page->set_align_items(YGAlignStretch);
    m_about_page->set_flex_grow(1);

    build_header();
    build_warranty();

    Separator* separator = m_about_page->emplace_back<Separator>(Orientation::Horizontal);
    separator->set_margin({PAGE_INSET, 0_fpx});
    separator->set_flex_shrink(0);

    build_authors();
}

void AboutDialog::build_header()
{
    Item* header = m_about_page->emplace_back<Item>();
    header->set_orientation(Orientation::Horizontal);
    header->set_align_items(YGAlignCenter);
    header->set_gap(20_fpx);
    header->set_padding(Paddings{PAGE_INSET, 12_fpx, PAGE_INSET, 16_fpx});
    header->set_flex_shrink(0);

    Icon* logo = header->emplace_back<Icon>(Render::Icon::PrusaSlicerIcon);
    logo->set_width(LOGO_SIZE);
    logo->set_height(LOGO_SIZE);
    logo->set_flex_shrink(0);

    Item* info = header->emplace_back<Item>();
    info->set_orientation(Orientation::Vertical);
    info->set_gap(4_fpx);
    info->set_flex_grow(1);

    // The part of the application name which starts with "Slicer" takes the accent color
    const std::string_view app_name{SLIC3R_APP_NAME};
    const size_t accent_position = app_name.rfind(TITLE_ACCENT_WORD);

    Item* title = info->emplace_back<Item>();
    title->set_orientation(Orientation::Horizontal);
    title->set_gap(0);

    const std::string title_start{app_name.substr(0, accent_position)};
    Text* title_start_text = title->emplace_back<Text>(title_start, Render::ImguiFontType::Bold);
    title_start_text->set_font_size(TITLE_FONT_SIZE);

    if (accent_position != std::string_view::npos) {
        const std::string title_accent{app_name.substr(accent_position)};
        Text* title_accent_text =
            title->emplace_back<Text>(title_accent, Render::ImguiFontType::Bold);
        title_accent_text->set_font_size(TITLE_FONT_SIZE);
        title_accent_text->set_text_color(m_theme->color_imgui(Platform::Color::AccentPrimary));
    }

    // TRN: {} is a placeholder for version number
    const std::string version = Biz::_u8L("Version {}");
    info->emplace_back<Text>(fmt::format(fmt::runtime(version), SLIC3R_VERSION));

    const ImColor secondary_color =
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled);

    // TRN About dialog. {} is a placeholder for the identifier of the application build.
    const std::string build = Biz::_u8L("Build {}");
    Text* build_text = info->emplace_back<Text>(fmt::format(fmt::runtime(build), SLIC3R_BUILD_ID));
    build_text->set_text_color(secondary_color);

    Text* system_text = info->emplace_back<Text>(system_info());
    system_text->set_text_color(secondary_color);
}

void AboutDialog::build_warranty()
{
    // TRN About dialog. {0} is a placeholder for the application name (e.g., "PrusaSlicer"),
    // {1} is a placeholder for the name of the license, which is shown as a link.
    const std::string warranty = Biz::_u8L(
        "{0} is provided \"as is\", without warranty of any kind. You use it, and the G-code "
        "it produces, at your own risk. See the {1} for details."
    );

    // The text is a row of its pieces, which wraps around the link of the license
    Item* warranty_row = m_about_page->emplace_back<Item>();
    warranty_row->set_orientation(Orientation::Horizontal);
    warranty_row->set_flex_wrap(YGWrapWrap);
    warranty_row->set_align_items(YGAlignCenter);
    warranty_row->set_padding(Paddings{PAGE_INSET, 0_fpx, PAGE_INSET, 18_fpx});
    warranty_row->set_flex_shrink(0);

    // The application name replaces its placeholder before the text is split
    const auto append_pieces = [this, warranty_row](std::string_view text)
    {
        const std::string formatted_text = fmt::format(fmt::runtime(text), SLIC3R_APP_NAME);
        for (const std::string& piece : wrappable_pieces(formatted_text)) {
            append_small_text(warranty_row, piece);
        }
    };

    const std::string_view warranty_view{warranty};
    const size_t link_position = warranty_view.find(LICENSE_PLACEHOLDER);
    append_pieces(warranty_view.substr(0, link_position));

    // The link is missing when the translated text does not contain its placeholder
    if (link_position != std::string_view::npos) {
        const std::string_view text_after_link =
            warranty_view.substr(link_position + LICENSE_PLACEHOLDER.size());
        // The pieces keep the space which follows them, so does the link
        std::string license_label{LICENSE_NAME};
        if (text_after_link.starts_with(' ')) {
            license_label += ' ';
        }
        LayoutButton* license_link = append_web_link(warranty_row, license_label, LICENSE_URL);
        license_link->label_object()->set_font_size(SMALL_FONT_SIZE);
        append_pieces(text_after_link);
    }
}

void AboutDialog::build_authors()
{
    // The read-only input lets the user select and copy the text, it scrolls on its own
    InputText* authors = m_about_page->emplace_back<InputText>("AboutAuthorsInput");
    authors->set_text(authors_plain_text(AUTHORS_MARKDOWN));
    // The multi-line flag belongs to another enumeration than the public flags
    ImGuiInputTextFlags authors_flags = ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_WordWrap;
    authors_flags |= ImGuiInputTextFlags_Multiline;
    authors->set_flags(authors_flags);
    // The input has its own inner padding, which adds to the left margin
    authors->set_margin(Margins{10_fpx, 12_fpx, 0_fpx, 8_fpx});
    // The authors take the height which the resized dialog leaves to the page
    authors->set_flex_grow(1);
    authors->set_min_height(0);
}

void AboutDialog::build_libraries_page()
{
    Item* libraries_page = m_stack_layout->emplace_back<Item>();
    libraries_page->set_object_name("AboutLibrariesPage");
    libraries_page->set_orientation(Orientation::Vertical);
    libraries_page->set_align_items(YGAlignStretch);
    libraries_page->set_flex_grow(1);

    // The name has to be unique, it identifies the scroll position of the area
    m_libraries_scroll_area = libraries_page->emplace_back<ScrollArea>("AboutLibrariesScrollArea");
    m_libraries_scroll_area->set_orientation(Orientation::Vertical);
    m_libraries_scroll_area->set_align_items(YGAlignStretch);
    m_libraries_scroll_area->set_gap(0);
    m_libraries_scroll_area->set_padding(Paddings{PAGE_INSET, 8_fpx, PAGE_INSET, 8_fpx});
    // The list takes the height which the resized dialog leaves to the page
    m_libraries_scroll_area->set_flex_grow(1);
    m_libraries_scroll_area->set_min_height(0);

    // TRN About dialog. Introduction of the list of the third-party libraries and fonts.
    const std::string introduction = Biz::_u8L(
        "License agreements of all following programs (libraries) are part of application "
        "license agreement"
    );
    m_libraries_introduction = m_libraries_scroll_area->emplace_back<Text>(introduction + ".");
    m_libraries_introduction->set_font_size(INTRODUCTION_FONT_SIZE);
    m_libraries_introduction->set_text_color(
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
    );
    m_libraries_introduction->set_wrap_mode(Text::WrapMode::Wrap);
    m_libraries_introduction->set_flex_shrink(0);

    // TRN About dialog. Followed by the copyright sign and the name of the copyright holder.
    const std::string copyright = Biz::_u8L("Copyright");
    for (const LibraryCopyright& library : LIBRARY_COPYRIGHTS) {
        Item* library_item = m_libraries_scroll_area->emplace_back<Item>();
        library_item->set_orientation(Orientation::Vertical);
        library_item->set_align_items(YGAlignStretch);
        library_item->set_gap(3_fpx);
        library_item->set_padding({0_fpx, 10_fpx});
        library_item->set_flex_shrink(0);

        LayoutButton* library_link = append_web_link(library_item, library.name, library.url);
        library_link->set_label_font_type(Render::ImguiFontType::Bold);
        library_link->set_self_align(YGAlignFlexStart);

        if (const std::string_view holder{library.holder}; !holder.empty()) {
            // "\xC2\xA9" is the UTF-8 encoded copyright sign
            Text* holder_text = append_small_text(
                library_item,
                fmt::format("{} \xC2\xA9 {}", copyright, holder)
            );
            holder_text->set_wrap_mode(Text::WrapMode::Wrap);
        }

        Separator* separator =
            m_libraries_scroll_area->emplace_back<Separator>(Orientation::Horizontal);
        separator->set_flex_shrink(0);
    }
}

void AboutDialog::build_footer()
{
    Separator* separator = add_separator();
    separator->set_flex_shrink(0);

    Item* footer = content()->emplace_back<Item>();
    footer->set_orientation(Orientation::Horizontal);
    footer->set_align_items(YGAlignCenter);
    footer->set_gap(10_fpx);
    footer->set_padding(Paddings{PAGE_INSET, 12_fpx, 6_fpx, 4_fpx});
    footer->set_flex_shrink(0);

    Item* copyright = footer->emplace_back<Item>();
    copyright->set_orientation(Orientation::Horizontal);
    copyright->set_align_items(YGAlignCenter);
    // Keeps the buttons at the right edge of the dialog
    copyright->set_flex_grow(1);

    append_small_text(copyright, COPYRIGHT_PRUSA_YEARS);
    LayoutButton* prusa_link = append_web_link(copyright, PRUSA_RESEARCH, PRUSA_RESEARCH_URL);
    prusa_link->label_object()->set_font_size(SMALL_FONT_SIZE);

    // TRN About dialog button. Copies the application name, version and build to the clipboard.
    const std::string copy_label = Biz::_u8L("Copy version info");
    LayoutButton* copy_button =
        footer->emplace_back<LayoutButton>(copy_label, Render::Icon::CopyForGizmo);
    copy_button->set_height(BUTTON_HEIGHT);
    copy_button->icon_object()->set_width(COPY_ICON_SIZE);
    copy_button->icon_object()->set_height(COPY_ICON_SIZE);
    copy_button->set_content_padding({10_fpx, 5_fpx});
    copy_button->set_content_align_items(YGAlignCenter);
    copy_button->set_content_justify_content(YGJustifyCenter);
    copy_button->set_flex_shrink(0);
    copy_button->callbacks().action = []() { ImGui::SetClipboardText(version_info().c_str()); };

    LayoutButton* footer_close_button = footer->emplace_back<LayoutButton>(Biz::_u8L("Close"));
    footer_close_button->set_min_width(BUTTON_MIN_WIDTH);
    footer_close_button->set_height(BUTTON_HEIGHT);
    footer_close_button->set_flex_shrink(0);
    footer_close_button->set_background_color(Platform::Color::AccentPrimary);
    footer_close_button->callbacks().action = [this]() { close_action(); };
}

Text* AboutDialog::append_small_text(Item* parent, const std::string& text)
{
    Text* small_text = parent->emplace_back<Text>(text);
    small_text->set_font_size(SMALL_FONT_SIZE);
    small_text->set_text_color(
        m_theme->color_imgui(Platform::Color::Text, Platform::ColorGroup::Disabled)
    );
    return small_text;
}

LayoutButton* AboutDialog::append_web_link(
    Item* parent,
    const std::string& label,
    const std::string& url
)
{
    LayoutButton* link = parent->emplace_back<LayoutButton>(label);
    link->set_background_color(Platform::Color::ButtonTransparent);
    link->set_label_color(m_theme->color_imgui(Platform::Color::TextLink));
    // The link is a part of a text, it takes only the space of its label
    link->set_content_padding(Paddings(0));
    link->set_cursor(ImGuiMouseCursor_Hand);
    link->set_tooltip(url);
    link->callbacks().action = [url]() { open_browser(OpenBrowserParams{.url = url}); };
    m_web_links.push_back(link);
    return link;
}

void AboutDialog::update_links_enabled()
{
    const bool enabled = hyperlinks_allowed();
    for (LayoutButton* link : m_web_links) {
        link->set_enabled(enabled);
    }
}

} // namespace Slic3r::App
