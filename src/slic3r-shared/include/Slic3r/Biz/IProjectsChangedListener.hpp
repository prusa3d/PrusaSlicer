#pragma once

#include "Slic3r/Domain/ElementRef.hpp"
#include "Slic3r/Domain/SelectionId.hpp"

#include <string>

namespace Slic3r::Biz {

class IProjectsChangedListener {
public:
    virtual ~IProjectsChangedListener() = default;

    virtual void on_project_added_uninitialized(Domain::SelectionId project_id) {}
    virtual void on_project_will_be_removed(Domain::SelectionId project_id) {}
    virtual void on_project_removed(Domain::SelectionId project_id) {}
    virtual void on_project_changed(Domain::SelectionId project_id) {}
    virtual void on_project_loaded(Domain::SelectionId project_id) {}
    virtual void on_project_saved(Domain::SelectionId project_id) {}
    virtual void on_project_load_failed(const std::string& error) {}
    virtual void on_project_save_failed(const std::string& error) {}
    virtual void on_file_load_started() {}
    virtual void on_geometry_only_imported() {}
    virtual void on_models_imported(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& instances
    )
    {}
    virtual void on_volumes_imported(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& volumes
    )
    {}
};

} // namespace Slic3r::Biz
