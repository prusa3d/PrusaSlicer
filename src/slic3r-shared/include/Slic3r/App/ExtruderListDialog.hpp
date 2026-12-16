#pragma once

#include "Slic3r/App/Yoga/Dialog.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {

class Navigator;

/**
 * @brief Edits the enabled extruders of the selected printer group. Opens with the extruders the
 * project uses switched on.
 */
class ExtruderListDialog : public Yoga::Dialog
{
public:
    ExtruderListDialog(Biz::ProjectInteractor& project_interactor, Navigator& navigator);
};

} // namespace Slic3r::App
