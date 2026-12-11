#include "Slic3r/App/ExportDestinationButton.hpp"

#include "Slic3r/App/Yoga/Icon.hpp"
#include "Slic3r/App/Yoga/Text.hpp"
#include "Slic3r/App/ConnectServiceName.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Network/ServiceConfig.hpp"

#include <algorithm>

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

using Biz::ExportDestination::ALL_EXPORT_DESTINATIONS;
using Biz::ExportDestination::ExportDestination;

namespace {

std::string connect_label(bool selectable)
{
    if (!selectable) {
        // TRN Export destination: upload G-code to Prusa Connect, shown disabled while nobody is signed in.
        return Biz::_u8L("Prusa Connect");
    }
    if (Biz::Network::ServiceConfig::instance().is_connect_local()) {
        return connect_service_name();
    }
    // TRN Export destination: upload G-code to the Prusa Connect cloud service.
    return Biz::_u8L("Prusa Connect (cloud)");
}

std::string destination_label(
    const Biz::ExportDestination::ExportDestinationInteractor& interactor,
    ExportDestination destination
)
{
    switch (destination) {
    // TRN Export destination: save G-code to a folder on this computer.
    case ExportDestination::LocalDrive: return Biz::_u8L("Local drive");
    // TRN Export destination: save G-code to a USB drive or SD card.
    case ExportDestination::RemovableDrive: return Biz::_u8L("Removable drive");
    case ExportDestination::Connect:
        return connect_label(interactor.can_select(destination));
    // TRN Export destination: upload G-code directly to the selected printer.
    case ExportDestination::PrintHost: return Biz::_u8L("Printer host");
    }
    return {};
}

Render::Icon destination_icon(ExportDestination destination)
{
    switch (destination) {
    case ExportDestination::LocalDrive: return Render::Icon::ExportToLocal;
    case ExportDestination::RemovableDrive: return Render::Icon::ExportToSD;
    case ExportDestination::Connect: return Render::Icon::ConnectUpload;
    case ExportDestination::PrintHost: return Render::Icon::PhysicalPrinterIcon;
    }
    return Render::Icon::None;
}

} // namespace

ExportDestinationButton::ExportDestinationButton(
    Biz::ExportDestination::ExportDestinationInteractor& interactor
) :
    Yoga::ComboBox("ExportDestinationButton"),
    m_listener_scope(interactor, *this),
    m_interactor(interactor)
{
    set_wheel_enabled(false);
    set_item_factory([this](int index, bool) { return make_entry(index); });
    callbacks().selection_changed = [this](int index)
    { m_interactor.select(ALL_EXPORT_DESTINATIONS[index]); };
    refresh();
}

void ExportDestinationButton::on_export_destination_changed()
{
    refresh();
}

void ExportDestinationButton::refresh()
{
    m_items.clear();
    for (ExportDestination destination : ALL_EXPORT_DESTINATIONS) {
        m_items.push_back(destination_label(m_interactor, destination));
    }
    items_changed();

    const auto selected = std::ranges::find(ALL_EXPORT_DESTINATIONS, m_interactor.selected());
    set_current_index(static_cast<int>(selected - ALL_EXPORT_DESTINATIONS.begin()));
}

Yoga::ItemPtr ExportDestinationButton::make_entry(int index)
{
    const ExportDestination destination = ALL_EXPORT_DESTINATIONS[index];

    auto entry = std::make_unique<Yoga::Item>();
    entry->set_flex_grow(1);
    entry->set_align_items(YGAlignCenter);
    entry->set_gap(6_fpx);
    entry->set_enabled(m_interactor.can_select(destination));

    Yoga::Icon* icon = entry->emplace_back<Yoga::Icon>(destination_icon(destination));
    icon->set_width(16_fpx);
    icon->set_height(16_fpx);
    icon->set_flex_shrink(0);

    Yoga::Text* label =
        entry->emplace_back<Yoga::Text>(destination_label(m_interactor, destination));
    label->set_wrap_mode(Yoga::Text::WrapMode::WrapElide);
    label->set_flex_grow(1);

    return entry;
}

} // namespace Slic3r::App
