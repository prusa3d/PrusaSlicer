#pragma once

#include "Slic3r/App/Scene/AbstractCameraGizmo.hpp"

#include <utility>

namespace Slic3r::App::Preview {

class PreviewCameraGizmo : public Scene::AbstractCameraGizmo
{
public:
    PreviewCameraGizmo(const Domain::Workbench& workbench, Biz::ProjectInteractor& project_interactor,
        Scene::ISceneProvider& scene_provider, Platform::AnimationManager& animation_manager,
        std::function<std::optional<double>()> rotation_center_z)
        : Scene::AbstractCameraGizmo(workbench, project_interactor, scene_provider, animation_manager,
                                     std::move(rotation_center_z)) {}

private:
    virtual bool any_draggable(Scene::GizmoEventContext& ctx) const override { return false; }
};

} // namespace Slic3r::App::Preview