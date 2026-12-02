#pragma once

#include "Slic3r/Domain/Preset/Types.hpp"

#include <cstddef>

namespace Slic3r::Biz::Preset {
class PresetInteractor;
}

namespace Slic3r::App {

class Navigator;

/**
 * @brief Asks the user to confirm removal of the selected user printer, print or material
 * (in @p slot_index) preset. If the user confirms and resolves the unsaved changes
 * (Biz::Preset::PresetSelectionCheck::can_remove_user_preset()), it is removed by
 * Biz::Preset::PresetInteractor::remove_user_preset().
 * If the preset can't be removed (see Biz::Preset::UserPresetRemovalPlan::Status), the user
 * is only informed about it. An error is shown if the removal fails.
 */
void remove_user_preset_with_confirmation(
    Navigator& navigator,
    Biz::Preset::PresetInteractor& preset_interactor,
    Domain::Preset::PresetKind kind,
    size_t slot_index
);

} // namespace Slic3r::App
