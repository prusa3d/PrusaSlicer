#pragma once

#include "Slic3r/Domain/SelectionId.hpp"

#include <cstddef>
#include <vector>

namespace Slic3r::Domain::Preset {
struct SelectedPreset;
} // namespace Slic3r::Domain::Preset

namespace Slic3r::Biz::Preset {

/** @brief Checks the MatDB materials linked to the material slots against their presets. */
class IMatDbLinkChecker
{
public:
    virtual ~IMatDbLinkChecker() = default;
    /**
     * @brief Returns the material slots of @p selected_preset whose preset isn't matched by
     * the linked MatDB material.
     */
    virtual std::vector<size_t> unmatched_matdb_link_slots(
        Domain::SelectionId project_id,
        const Domain::Preset::SelectedPreset& selected_preset
    ) const = 0;
};

} // namespace Slic3r::Biz::Preset
