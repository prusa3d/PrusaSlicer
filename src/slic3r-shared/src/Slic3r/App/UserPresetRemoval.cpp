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
    if (!preset_interactor.is_user_preset_selected(kind, slot_index)) {
        return;
    }

    const std::string preset_name = preset_interactor.selected_preset_name(kind, slot_index);
    if (preset_interactor.is_user_preset_file_shared(kind, slot_index)) {
        navigator.yes_no_cancel(
            Biz::_u8L("Remove preset"),
            Slic3r::format(
                Biz::_u8L("The preset \"%1%\" can't be removed, its file contains other presets "
                          "too."),
                preset_name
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
    navigator.yes_no_cancel(
        Biz::_u8L("Remove preset"),
        Slic3r::format(Biz::_u8L("Do you want to remove the preset \"%1%\"?"), preset_name)
            + "\n\n" + Biz::_u8L("This action is not reversible."),
        [&preset_interactor, kind, slot_index, preset_name]
        {
            if (!Biz::Preset::PresetSelectionCheck::can_remove_user_preset(
                    preset_interactor,
                    kind,
                    slot_index
                ))
            {
                return;
            }
            if (!preset_interactor.remove_user_preset(kind, slot_index)) {
                // This message box is still open, so the error is shown by a standalone dialog.
                AppServices::instance().dialog_manager().show_error_dialog(Slic3r::format(
                    Biz::_u8L("The preset \"%1%\" wasn't removed, its file can't be deleted."),
                    preset_name
                ));
            }
        },
        [] {},
        [] {},
        yes_no_buttons
    );
}

} // namespace Slic3r::App
