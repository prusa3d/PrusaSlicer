#pragma once

#include "Slic3r/App/Yoga/ComboBox.hpp"
#include "Slic3r/Biz/ExportDestination/ExportDestination.hpp"
#include "Slic3r/Biz/ExportDestination/ExportDestinationInteractor.hpp"
#include "Slic3r/Biz/ExportDestination/IExportDestinationChangedListener.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

namespace Slic3r::App {

class ExportDestinationButton :
    public Yoga::ComboBox,
    public Biz::ExportDestination::IExportDestinationChangedListener
{
public:
    explicit ExportDestinationButton(Biz::ExportDestination::ExportDestinationInteractor& interactor);

    void on_export_destination_changed() override;

private:
    void refresh();
    Yoga::ItemPtr make_entry(int index);

    Biz::ListenerScope<
        Biz::ExportDestination::IExportDestinationChangedListener,
        Biz::ExportDestination::ExportDestinationInteractor,
        ExportDestinationButton>
        m_listener_scope;

    Biz::ExportDestination::ExportDestinationInteractor& m_interactor;
};

} // namespace Slic3r::App
