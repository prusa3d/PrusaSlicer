#pragma once

#include "Slic3r/App/ModalDialog.hpp"
#include "Slic3r/App/Yoga/Dialog.hpp"
#include "Slic3r/Biz/ExtruderUsage.hpp"

#include <functional>
#include <vector>

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {

class Navigator;

/**
 * @brief Lets the user choose the enabled extruder that takes over the uses of each disabled one.
 */
class ExtruderMergeDialog : public Yoga::Dialog
{
public:
    using Done = std::function<void(const Biz::ExtruderTargets&)>;

    ExtruderMergeDialog(
        Biz::ProjectInteractor& project_interactor,
        const std::vector<Biz::ExtruderUsage>& usages,
        const std::vector<bool>& enabled,
        Done done,
        Navigator& navigator
    );

protected:
    void close_action() override;

private:
    void add_row(const Biz::ExtruderUsage& usage, const std::vector<bool>& enabled);

    Biz::ProjectInteractor& m_project_interactor;
    Navigator& m_navigator;
    Done m_done;
    ModalDialog m_reopen;
    Biz::ExtruderTargets m_targets;
};

} // namespace Slic3r::App
