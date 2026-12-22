#pragma once

#include "Slic3r/Domain/SelectionId.hpp"
#include "Slic3r/InvokeLaterBag.hpp"

namespace Slic3r::Biz::Preset {

/** @brief Adapts data depending on the printer of a printer group to a newly selected printer. */
class IPrinterChangeAdapter
{
public:
    virtual ~IPrinterChangeAdapter() = default;
    /**
     * @brief Called with the new printer selected, before any listener is notified.
     *
     * @param listener_notifications Receives the notifications of the adapted data.
     */
    virtual void adapt_to_printer(
        Domain::SelectionId project_id,
        Domain::SelectionId config_container_id,
        InvokeLaterBag& listener_notifications
    ) = 0;
};

} // namespace Slic3r::Biz::Preset
