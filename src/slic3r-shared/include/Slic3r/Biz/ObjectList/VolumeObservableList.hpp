#pragma once

#include "Slic3r/Biz/ObservableList.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::Domain {
enum class ModelVolumeType : int;
} // namespace Slic3r::Domain

namespace Slic3r::Biz::ObjectList {

struct Volume
{
    size_t obj_id;
    size_t vol_id;
    Domain::ModelVolumeType type;
    std::string name = std::string{};
    bool is_text{false};
    bool is_svg{false};
    bool selected{false};
    std::optional<size_t> config_container_id;
    /** @brief Bed whose object row lists this volume, nullopt for "Out of bed". */
    std::optional<size_t> bed_id;
    /** @brief Errors remain in the mesh, the ones repaired while loading it do not count. */
    bool has_remaining_mesh_errors{false};
};

class VolumeObservableList : public Biz::IObservableList<Volume>
{
public:
    VolumeObservableList(
        Biz::ProjectInteractor& project_interactor,
        size_t project_id,
        size_t object_id,
        std::optional<size_t> config_container_id,
        std::optional<size_t> bed_id
    );

    const Volume& at(size_t index) const override;

    size_t size() const override;

    void update_data();

    void refresh_name(size_t volume_id);

    /** @return true if errors remain in the mesh of any listed volume. */
    bool has_remaining_mesh_errors() const;

private:
    std::vector<Volume> m_items;

    Biz::ProjectInteractor& m_project_interactor;
    size_t m_project_id;
    size_t m_object_id;
    std::optional<size_t> m_config_container_id;
    std::optional<size_t> m_bed_id;
};

} // namespace Slic3r::Biz::ObjectList
