#include "Slic3r/App/ExtruderListDialog.hpp"

#include "Slic3r/App/ExtruderListForm.hpp"
#include "Slic3r/App/Navigator.hpp"

#include "Slic3r/Biz/I18N.hpp"

using namespace Slic3r::App::Yoga;

namespace Slic3r::App {

ExtruderListDialog::
    ExtruderListDialog(Biz::ProjectInteractor& project_interactor, Navigator& navigator) :
    Dialog({Biz::_u8L("Edit extruders")}, "ExtruderListDialog")
{
    content_item()->set_modal(true);
    content_item()->set_width(360_fpx);

    ExtruderListForm* form =
        content()->emplace_back<ExtruderListForm>(project_interactor, navigator, true);
    form->set_flex_grow(1);
    form->callbacks().finished = [this, &navigator]
    {
        if (opened()) {
            navigator.set_modal_dialog(ModalDialog::None);
        }
    };
    callbacks().opened                 = [form] { form->edit_used_extruders(); };
    close_button()->callbacks().action = [form] { form->set_editing(false); };
}

} // namespace Slic3r::App
