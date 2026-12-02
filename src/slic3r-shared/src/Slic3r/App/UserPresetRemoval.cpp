#include "Slic3r/App/UserPresetRemoval.hpp"

#include "Slic3r/App/AppServices.hpp"
#include "Slic3r/App/IDialogManager.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Preset/PresetInteractor.hpp"
#include "Slic3r/Biz/Preset/PresetSelectionCheck.hpp"
#include "Slic3r/LegacyFormat.hpp"

namespace Slic3r::App {

void remove_user_preset_with_confirmation(
    Navigator& navigator,
    Biz::Preset::PresetInteractor& preset_interactor,
    Domain::Preset::PresetKind kind,
    size_t slot_index
)
{
    using Status = Biz::Preset::UserPresetRemovalPlan::Status;

    const Biz::Preset::UserPresetRemovalPlan plan =
        preset_interactor.user_preset_removal_plan(kind, slot_index);
    if (plan.status == Status::NotUserPreset) {
        return;
    }

    if (!plan.is_removable()) {
        navigator.yes_no_cancel(
            Biz::_u8L("Remove preset"),
            Slic3r::format(
                plan.status == Status::FileShared ?
                    Biz::_u8L("The preset \"%1%\" can't be removed, its file contains other "
                              "presets too.") :
                    Biz::_u8L("The preset \"%1%\" can't be removed, there is no other preset "
                              "to select instead."),
                plan.name
            ),
            nullptr,
            nullptr,
            [] {},
            IMsgBoxProvider::DialogButtons(IMsgBoxProvider::CancelButton)
        );
        return;
    }

    constexpr auto yes_no_buttons = IMsgBoxProvider::DialogButtons(
        IMsgBoxProvider::AcceptButton | IMsgBoxProvider::RejectButton
    );
    std::string message =
        Slic3r::format(Biz::_u8L("Do you want to remove the preset \"%1%\"?"), plan.name);
    if (plan.used_in_other_config_containers) {
        message += "\n\n"
            + Biz::_u8L("The preset is selected elsewhere in the open projects too.\n"
                        "It will be kept there as a preset stored in the project only.");
    }
    message += "\n\n" + Biz::_u8L("This action is not reversible.");

    navigator.yes_no_cancel(
        Biz::_u8L("Remove preset"),
        message,
        [&preset_interactor, plan]
        {
            if (!Biz::Preset::PresetSelectionCheck::can_remove_user_preset(
                    preset_interactor,
                    plan
                ))
            {
                return;
            }
            if (!preset_interactor.remove_user_preset(plan)) {
                // This message box is still open, so the error is shown by a standalone dialog.
                AppServices::instance().dialog_manager().show_error_dialog(Slic3r::format(
                    Biz::_u8L("The preset \"%1%\" wasn't removed, its file can't be deleted."),
                    plan.name
                ));
            }
        },
        [] {},
        [] {},
        yes_no_buttons
    );
}

} // namespace Slic3r::App
