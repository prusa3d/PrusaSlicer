#include "Slic3r/Biz/FileLoadingLogic.hpp"
#include "Slic3r/Biz/Format/STL.hpp"
#include "Slic3r/Biz/Format/SVG.hpp"
#include "Slic3r/Biz/Format/OBJ.hpp"
#include "Slic3r/Biz/Format/STEP.hpp"
#include "Slic3r/Biz/Format/3mf.hpp"
#include "Slic3r/Biz/Config/3mf_legacy.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"
#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/BoundingBox.hpp"
#include "Slic3r/Biz/Algorithms/Geometry/ConvexHull.hpp"
#include "Slic3r/Biz/Algorithms/ModelObject.hpp"
#include "Slic3r/Biz/Algorithms/ModelVolume.hpp"
#include "Slic3r/Biz/Algorithms/Point.hpp"
#include "Slic3r/Biz/Algorithms/VirtualExtruder.hpp"
#include "Slic3r/Biz/Algorithms/Color.hpp"
#include "Slic3r/Biz/Algorithms/ColorMatching.hpp"
#include "Slic3r/Biz/Algorithms/TriangleSelector.hpp"
#include "Slic3r/Biz/Scene/Selection.hpp"
#include "Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp"
#include "Slic3r/Biz/Platform/IAppConfigProvider.hpp"

#include "Slic3r/Biz/Algorithms/Bed.hpp"
#include "Slic3r/Biz/Algorithms/Polygon.hpp"
#include "Slic3r/Biz/Scene/BedFactory.hpp"

#include "Slic3r/Biz/Utils/LocalPath.hpp"
#include "Slic3r/Biz/Utils/Transformation.hpp"
#include "Slic3r/Directories.hpp"
#include "Slic3r/Domain/Preset/Bundle.hpp"
#include "Slic3r/Log.hpp"

#include "tl/expected.hpp"

#include <boost/filesystem.hpp>
#include <boost/algorithm/string/predicate.hpp>

#include "Slic3r/Biz/IMessageDialogProvider.hpp"
#include "Slic3r/Biz/I18N.hpp"
#include "Slic3r/Biz/Config/ConfigLegacy.hpp"

#include <algorithm>
#include <map>
#include <ranges>
#include <fmt/format.h>

using Slic3r::Biz::Algorithms::ModelObject::add_volume;

namespace Slic3r::Biz::FileLoadingLogic {

static constexpr const double volume_threshold_inches = 9.0; // 9 = 3*3*3;
static constexpr const double volume_threshold_meters = 0.001; // 0.001 = 0.1*0.1*0.1
static constexpr const double zero_volume             = 0.0000001;

struct FileLoadError
{
    std::string message;
    bool user_cancelled = false;

    static FileLoadError cancelled() { return {"", true}; }
    static FileLoadError error(std::string msg) { return {std::move(msg), false}; }
};

using namespace Domain;

static bool looks_like_imperial_units(const TriangleMeshStats& stats)
{
    return stats.volume < volume_threshold_inches;
}

static bool looks_like_saved_in_meters(const TriangleMeshStats& stats)
{
    return stats.volume < volume_threshold_meters;
}

static bool has_zero_volume(const TriangleMeshStats& stats)
{
    return stats.volume < zero_volume //
        && stats.volume
        >= 0.f; // temporary check for the non-legacy project files, where volume is incorrect
}

static void convert_from_imperial_units(TriangleMesh& mesh)
{
    Vec3f versor = 25.4f * Vec3f::Ones();
    mesh.scale(versor);
}

static void convert_from_meters(TriangleMesh& mesh)
{
    Vec3f versor = 1000.f * Vec3f::Ones();
    mesh.scale(versor);
}

// ToDo may be it's not a better place for this function
// It will be used by CutGizmo in the feature
static TriangleMeshStats get_object_mesh_stats(const ModelObject* object)
{
    TriangleMeshStats full_stats;
    full_stats.volume = 0.f;

    // fill full_stats from all objet's meshes
    for (ModelVolume* volume : object->volumes) {
        const TriangleMeshStats& stats = volume->mesh().stats();

        // initialize full_stats (for repaired errors)
        full_stats.open_edges += stats.open_edges;
        full_stats.repaired_errors.merge(stats.repaired_errors);

        // another used satistics value
        if (volume->is_model_part()) {
            Transform3d trans = object->instances.empty() ?
                volume->get_matrix() :
                (volume->get_matrix() * object->instances[0]->get_matrix());
            full_stats.volume +=
                stats.volume * std::fabs(trans.matrix().block(0, 0, 3, 3).determinant());
            full_stats.number_of_parts += stats.number_of_parts;
        }
    }

    return full_stats;
}

static void convert_to_multipart_object(Model& model)
{
    assert(model.objects.size() >= 2);
    if (model.objects.size() < 2)
        return;

    Model tmp_model = Model();
    tmp_model.add_object();

    ModelObject* object = tmp_model.objects[0];
    object->input_file  = model.objects.front()->input_file;
    object->name = boost::filesystem::path(model.objects.front()->input_file).stem().string();
    // FIXME copy the config etc?

    for (const ModelObject* o : model.objects) {
        for (const ModelVolume* v : o->volumes) {
            // If there are more than one object, put all volumes together
            // Each object may contain any number of volumes and instances
            // The volumes transformations are relative to the object containing them...
            Domain::Transformation trafo_volume = v->get_transformation();
            // Revert the centering operation.
            trafo_volume.set_offset(trafo_volume.get_offset() - o->origin_translation);
            int counter      = 1;
            auto copy_volume = [o, &counter](ModelVolume* new_v)
            {
                assert(new_v != nullptr);
                new_v->name = (counter > 1) ? o->name + "_" + std::to_string(counter++) : o->name;
                return new_v;
            };
            if (o->instances.empty()) {
                copy_volume(object->add_volume(*v))->set_transformation(trafo_volume);
            } else {
                for (const ModelInstance* i : o->instances)
                    // ...so, transform everything to a common reference system (world)
                    copy_volume(object->add_volume(*v))
                        ->set_transformation(i->get_transformation() * trafo_volume);
            }
        }
    }

    // Note: Don't add default insatnce here.
    // It will be added later during put the model on the bed.

    model.clear_objects();
    model.add_object(*object);
}

enum class Answer
{
    Default,
    Yes,
    No
};

static Answer to_answer(const std::optional<bool>& answer)
{
    if (!answer.has_value()) {
        return Answer::Default;
    }

    return *answer ? Answer::Yes : Answer::No;
}

struct StepLoadingMultiple
{
    double linear_precision;
    double angle_precision;
    bool dismiss = false;
};

static void process_mesh(
    ImportedFileData& file_data,
    Answer* answer_convert_from_meters,
    Answer* answer_convert_from_imperial_units,
    IMessageDialogProvider* dialog_provider
)
{
    TriangleMesh& mesh             = file_data.mesh.value();
    const std::string& input_file  = file_data.file_name;
    const TriangleMeshStats& stats = mesh.stats();

    if (looks_like_saved_in_meters(stats)) {
        Answer answer = answer_convert_from_meters ? *answer_convert_from_meters : Answer::Default;
        if (answer_convert_from_meters && *answer_convert_from_meters == Answer::Default) {
            if (dialog_provider) {
                dialog_provider->show_rich_yesno_dialog(
                    _u8L("The object is too small"),
                    fmt::vformat(
                        // TRN {} is the name of the loaded file
                        _u8L(
                            "The dimensions of the object from file {} seem to be defined in meters.\n"
                            "The internal unit of PrusaSlicer is a millimeter. Do you want to recalculate the dimensions of the object?"
                        ),
                        fmt::make_format_args(input_file)
                    ) + "\n",

                    _u8L("Apply to all the remaining small objects being loaded."),
                    [&](bool dlg_answer) { answer = dlg_answer ? Answer::Yes : Answer::No; },
                    [&](bool checked)
                    {
                        if (checked)
                            *answer_convert_from_meters = answer;
                    }
                );
            }
        }

        if (answer == Answer::Yes) {
            convert_from_meters(mesh);
            file_data.is_converted_from_meters = true;
        }
    } else if (looks_like_imperial_units(stats)) {
        Answer answer = answer_convert_from_imperial_units ? *answer_convert_from_imperial_units :
                                                             Answer::Default;
        if (answer_convert_from_imperial_units
            && *answer_convert_from_imperial_units == Answer::Default)
        {
            if (dialog_provider) {
                dialog_provider->show_rich_yesno_dialog(
                    _u8L("The object is too small"),
                    fmt::vformat(
                        // TRN {} is the name of the loaded file
                        _u8L(
                            "The dimensions of the object from file {} seem to be defined in inches.\n"
                            "The internal unit of PrusaSlicer is a millimeter. Do you want to recalculate the dimensions of the object?"
                        ),
                        fmt::make_format_args(input_file)
                    ) + "\n",

                    _u8L("Apply to all the remaining small objects being loaded."),
                    [&](bool dlg_answer) { answer = dlg_answer ? Answer::Yes : Answer::No; },
                    [&](bool checked)
                    {
                        if (checked)
                            *answer_convert_from_imperial_units = answer;
                    }
                );
            }
        }

        if (answer == Answer::Yes) {
            convert_from_imperial_units(mesh);
            file_data.is_converted_from_inches = true;
        }
    }
}

static void remove_objects_with_zero_volume(
    Model& model,
    const std::string& file_name,
    IMessageDialogProvider* dialog_provider
)
{
    if (model.objects.size() == 0)
        return;

    int removed = 0;
    for (int i = int(model.objects.size()) - 1; i >= 0; i--)
        if (has_zero_volume(get_object_mesh_stats(model.objects[i]))) {
            model.delete_object(size_t(i));
            removed++;
        }
    if (removed > 0 && dialog_provider) {
        dialog_provider->show_info_dialog(
            fmt::vformat(
                _L_PLURAL_u8(
                    "Some object size from file {} appears to be zero.\n"
                    "This object has been removed from the model.",
                    "Some objects size from file {} appears to be zero.\n"
                    "These objects have been removed from the model.",
                    removed
                ),
                fmt::make_format_args(file_name)
            ) + "\n",
            _u8L("The size of the object is zero")
        );
    }
}

// The following is only used to convert projects from PS 2.x.
static std::array<int, 2> index2grid_coords(size_t index)
{
    std::array<int, 2> result{0, 0};
    if (index == 0) {
        return result;
    }

    int id = index;
    ++id;
    int a = 1;
    while ((a + 1) * (a + 1) < id)
        ++a;
    id        = id - a * a;
    result[0] = a;
    result[1] = a;
    if (id <= a)
        result[1] = id - 1;
    else
        result[0] = id - a - 1;

    return result;
}

// The following is only used to convert projects from PS 2.x.
static Domain::Vec3d get_bed_translation(int id, double size_x, double size_y, bool legacy_layout)
{
    if (id == 0)
        return Vec3d::Zero();
    int x = 0;
    int y = 0;
    if (legacy_layout)
        x = id;
    else {
        std::array<int, 2> coords{index2grid_coords(id)};
        x = coords[0];
        y = coords[1];
    }

    // As for the m_legacy_layout switch, see comments at definition of bed_gap_relative.
    Vec2d gap    = Vec2d::Ones() * std::min(100., std::hypot(size_x, size_y) * (3. / 10.));
    double gap_x = (legacy_layout ? size_x * (2. / 10.) : gap.x());
    return Vec3d(
        x * (size_x + gap_x),
        y * (size_y + gap.y()), // When using legacy layout, y is zero anyway.
        0.
    );
}

// The following is only used to convert projects from PS 2.x.
// The function fills in bed_offsets in Loaded3MF based on
// instance positions, just like PS 2.x would.
static void infer_bed_positions_and_create_beds(Loaded3MF& loaded_3mf)
{
    if (loaded_3mf.config_containers_data.size() != 1)
        return;
    const auto& cp = loaded_3mf.config_containers_data.front().config_pack;
    std::vector<Vec2d> pts;
    double max_height = 0.;
    if (std::holds_alternative<Domain::ConfigPackFDM>(cp)) {
        pts = std::get<Domain::ConfigPackFDM>(cp)
                  .printer.items.opt("bed_shape")
                  .get<std::vector<Vec2d>>();
        max_height =
            std::get<Domain::ConfigPackFDM>(cp).printer.items.opt("max_print_height").get<double>();
    } else {
        pts = std::get<Domain::ConfigPackSLA>(cp)
                  .sla_printer_settings.items.opt("bed_shape")
                  .get<std::vector<Vec2d>>();
        max_height = std::get<Domain::ConfigPackSLA>(cp)
                         .sla_printer_settings.items.opt("max_print_height")
                         .get<double>();
    }

    Domain::BedCreationData data{
        .type = Algorithms::Bed::detect_bed_type_from_contour(pts),
        .contour = pts,
        .contour_mesh = Algorithms::Bed::bed_contour_as_its(pts),
        .max_print_height = float(max_height)
    };
    auto bed = Domain::Bed::create(data);

    double size_x = bed.contour_aabb_extent().x();
    double size_y = bed.contour_aabb_extent().y();

    std::vector<Domain::BedInstance> bed_instances;
    for (size_t i = 0; i < 9; ++i) {
        bed_instances.emplace_back(bed);
        bed_instances.back().transformation.set_offset(
            get_bed_translation(i, size_x, size_y, false)
        );
    }

    const AABBMesh bed_aabb_mesh     = Algorithms::Bed::bed_contour_as_aabb_mesh(bed);
    const Polygon scaled_bed_contour = Algorithms::Polygon::scaled(bed.contour());

    // Find the max index of occupied beds
    // If there is none occupied, leave at least one bed (index 0)
    int max_bed_index = 0;
    for (ModelObject* mo : loaded_3mf.model.objects) {
        for (ModelInstance* mi : mo->instances) {
            const auto bb = Algorithms::BoundingBox::to_2d(Algorithms::ModelObject::instance_bounding_box(*mo, *mi));
            const auto ch_2d = Algorithms::Point::unscaled(Algorithms::ModelObject::convex_hull_2d(*mo, mi->get_matrix()).points);

            for (int i = 0; i < 9; ++i) {
                Algorithms::Bed::BedInstanceCollisionData bi_collision_data(
                    bed_instances[i],
                    &bed_aabb_mesh,
                    &scaled_bed_contour
                );
                if (contains_2d(bi_collision_data, bb, ch_2d) == Algorithms::Bed::BedContainmentState::Inside) {
                    max_bed_index = std::max(max_bed_index, i);
                    break;
                }
            }
        }
    }

    for (int i = 0; i <= max_bed_index; ++i) {
        const Vec3d& bed_offset = bed_instances[i].transformation.get_offset();
        loaded_3mf.config_containers_data.front().bed_offsets.emplace_back(
            bed_offset.x(),
            bed_offset.y()
        );
    }
}

using OptionalPresetBundle = std::optional<std::reference_wrapper<const Domain::Preset::Bundle>>;

namespace {
void fix_volume_transformation(ModelVolume& volume) {
    if (!volume.emboss_shape.has_value())
        return;
    std::optional<Transform3d> &fix_opt = volume.emboss_shape->legacy_fix_3mf_tr;
    if (!fix_opt.has_value())
        return; // version without storing fix matrix (can't help)

    // The legacy fix expects a mesh centered at its bounding box center.
    Transform3d mesh_trafo = *fix_opt;
    mesh_trafo.translate(-Algorithms::BoundingBox::center(volume.mesh().bounding_box()));

    TriangleMesh mesh = volume.mesh();
    mesh.transform(mesh_trafo, true);

    volume.set_transformation(volume.get_matrix() * mesh_trafo.inverse());
    volume.set_mesh(std::move(mesh));
    Algorithms::ModelVolume::calculate_convex_hull(volume);
    // The SLA points and holes are in mesh coordinates.
    Domain::SLA::transform(volume.sla_support_points, mesh_trafo);
    Domain::SLA::transform(volume.sla_drain_holes, mesh_trafo);

    // data for fix transformation is not useable anymore
    fix_opt.reset();
}

// For legacy 3mf tranform triangles by fix tr mat
void fix_svg_and_text_transformation(Loaded3MF& loaded_3mf) {
    for (ModelObject* object_ptr : loaded_3mf.model.objects) {
        if (object_ptr == nullptr)
            continue; // should not appear but One never know
        for (ModelVolume* volume_ptr: object_ptr->volumes) {
            if (volume_ptr == nullptr)
                continue; // should not appear but One never know
            fix_volume_transformation(*volume_ptr);
        }
    }
}
}

using VolumeTrafos = std::vector<Domain::Transform3d>;
using InstanceTrafos = std::vector<Domain::Transform3d>;

struct Trafos {
    VolumeTrafos volume_trafos;
    InstanceTrafos instance_trafos;
};

class TrafoMap
{
public:
    void insert(const VolumeTrafos& volume_trafos, const Domain::Transform3d& instance_trafo)
    {
        const auto it{std::ranges::find_if(
            m_trafos,
            [&](const Trafos& trafos)
            { return is_approx_equal(volume_trafos, trafos.volume_trafos); }
        )};
        if (it != m_trafos.end()) {
            it->instance_trafos.push_back(instance_trafo);
        } else {
            m_trafos.push_back(Trafos{volume_trafos, {instance_trafo}});
        }
    }

    const std::vector<Trafos>& get_trafos() const
    {
        return m_trafos;
    }

private:
    static bool is_approx_equal(
        const std::vector<Domain::Transform3d>& a,
        const std::vector<Domain::Transform3d>& b
    )
    {
        if (a.size() != b.size()) {
            return false;
        }
        for (std::size_t i{}; i < a.size(); ++i) {
            if (!a[i].isApprox(b[i], 1e-6)) {
                return false;
            }
        }

        return true;
    }

    std::vector<Trafos> m_trafos;
};

/* @brief Makes sure that instance transform is just xy translation and rotation
 * around z and bakes everything else directly to the object volumes. */
static void bake_in_legacy_transorms(Loaded3MF& loaded_3mf)
{
    for (ModelObject* object : loaded_3mf.model.objects) {
        TrafoMap trafo_map;

        for (ModelInstance* instance : object->instances) {
            const Domain::Transform3d& instance_trafo{instance->get_matrix()};
            if (changes_z_rotation_or_position(instance_trafo.matrix())) {
                const Domain::SquareMatrix3d rotation{instance_trafo.rotation()};
                const double yaw{std::atan2(rotation(1, 0), rotation(0, 0))};
                const Domain::SquareMatrix3d rotation_z{
                    Eigen::AngleAxisd(yaw, Domain::Vec3d::UnitZ()).toRotationMatrix()
                };
                const Domain::Vec3d translation_xy{
                    instance_trafo.translation().x(),
                    instance_trafo.translation().y(),
                    0.0
                };
                Domain::Transform3d new_instance_trafo{Domain::Transform3d::Identity()};
                new_instance_trafo.translate(translation_xy);
                new_instance_trafo.rotate(rotation_z);

                VolumeTrafos new_volume_trafos;
                for (ModelVolume* volume : object->volumes) {
                    Domain::Transform3d world_transform{
                        instance_trafo * volume->get_transformation().get_matrix()
                    };
                    Domain::Transform3d new_volume_trafo{
                        new_instance_trafo.inverse() * world_transform
                    };
                    new_volume_trafos.push_back(new_volume_trafo);
                }
                trafo_map.insert(new_volume_trafos, new_instance_trafo);
            } else {
                VolumeTrafos volume_trafos;
                for (ModelVolume* volume : object->volumes) {
                    volume_trafos.push_back(volume->get_transformation().get_matrix());
                }
                trafo_map.insert(volume_trafos, instance_trafo);
            }
        }
        if (trafo_map.get_trafos().size() != 1) {
            // This happens if the 3mf contains transformations, such that there is no way to
            // bake them into volume transformations of a **single** object.
            // This should not happen, for older slice3r projects, but in the end anyone can modify
            // the 3mf in any way.

            // If this is a problem **in the wild**, we can always remove this exception and create a
            // new object for each trafo_map[1...N].
            throw Loaded3MFException{
                Read3mfIssue{Read3mfIssueType::legacy_loader_failed, _u8L("Invalid transformations!")}
            };
        }
        const InstanceTrafos& new_instance_trafos{trafo_map.get_trafos().front().instance_trafos};
        const VolumeTrafos& new_volume_trafos{trafo_map.get_trafos().front().volume_trafos};
        ASSERT(object->instances.size() == new_instance_trafos.size());
        ASSERT(object->volumes.size() == new_volume_trafos.size());

        for (std::size_t i{}; i < object->instances.size(); ++i) {
            object->instances[i]->set_transformation(Transformation{new_instance_trafos[i]});
        }
        for (std::size_t i{}; i < object->volumes.size(); ++i) {
            object->volumes[i]->set_transformation(Transformation{new_volume_trafos[i]});
        }
    }
}

// The following function is used to load projects from PS 2.x.
static Loaded3MF load_legacy_project(const std::string& file_path, OptionalPresetBundle bundle)
{
    Loaded3MF loaded_3mf;
    loaded_3mf.config_containers_data.emplace_back();

    auto& config_pack = loaded_3mf.config_containers_data.back().config_pack;
    LegacyPresetMetadata hw_printer;
    std::string error_message;
    if (!Slic3rLegacy::load_3mf_legacy(
            file_path.c_str(),
            config_pack,
            hw_printer,
            &loaded_3mf.model,
            false,
            loaded_3mf.version,
            loaded_3mf.config_containers_data.back().wipe_towers,
            loaded_3mf.config_containers_data.back().custom_gcodes,
            loaded_3mf.config_containers_data.back().virtual_extruders_config,
            &error_message
        ))
        throw Loaded3MFException(Read3mfIssue(
            Read3mfIssueType::legacy_loader_failed,
            error_message.empty() ? _u8L("Loading of legacy 3MF failed.") : error_message
        ));

    // The old slicer did not store HW configuration in the current sense. We must heuristically
    // construct a meaningful SelectedPresetMetadata here by doing something like
    //
    if (bundle.has_value()) {
        auto result =
            Preset::IO::load_legacy_preset_metadata(hw_printer, config_pack, bundle->get(), loaded_3mf.vendor_bundles);
        if (result.has_value()) {
            auto& preset_metadata = loaded_3mf.config_containers_data.front().preset;
            // FIXME: get relevant metadata from DynamicPrintConfig
            // preset_metadata.printer.name = config_pack;
            preset_metadata = result.value();
            const size_t n_tools = preset_metadata.hw_config.tool_count;
            ASSERT(preset_metadata.tools.size() == n_tools);
            if (std::holds_alternative<ConfigPackFDM>(config_pack)) {
                auto& fdm_config = std::get<ConfigPackFDM>(config_pack);
                if (fdm_config.tool.size() > n_tools) {
                    fdm_config.tool.resize(n_tools);
                    hw_printer.tools.resize(n_tools);
                    fdm_config.resize_tool_parity_items(n_tools, true);
                }
                ASSERT(fdm_config.tool.size() == preset_metadata.tools.size());
                ASSERT(hw_printer.tools.size() == preset_metadata.tools.size());
            }

            const std::size_t slot_count{preset_metadata.hw_config.material_slot_count()};
            // If there is a single material for a multi slot printer,
            // copy the first material to all the slots.
            if (preset_metadata.materials.size() == 1 && slot_count > 1) {
                Domain::ConfigPackFDM* config_pack_fdm{std::get_if<Domain::ConfigPackFDM>(&config_pack)};
                while (preset_metadata.materials.size() < slot_count) {
                    preset_metadata.materials.push_back(preset_metadata.materials.front());
                    if (config_pack_fdm) {
                        config_pack_fdm->filament.push_back(config_pack_fdm->filament.front());
                    }
                }
            }

            ASSERT(preset_metadata.materials.size() == slot_count);
        } else
            throw Loaded3MFException(
                Read3mfIssue(Read3mfIssueType::legacy_loader_failed, result.error())
            );
    }
    //
    // This will provide enough info to create a complete Preset further down the road.

    // Old project did not store bed positions explicitly.
    if (loaded_3mf.version && *loaded_3mf.version < Semver(3, 0, 0)) {
        infer_bed_positions_and_create_beds(loaded_3mf);
    
        // Old project contain baked tranformation matrix of the volumes.
        fix_svg_and_text_transformation(loaded_3mf);
    }

    bake_in_legacy_transorms(loaded_3mf);

    loaded_3mf.filepath_3mf = file_path;
    return loaded_3mf;
}

static Loaded3MF with_right_handed_instances(Loaded3MF loaded_3mf)
{
    for (ModelObject* object : loaded_3mf.model.objects) {
        Biz::Algorithms::ModelObject::normalize_instance_handedness(*object);
    }
    return loaded_3mf;
}

Loaded3MF
load_from_project(const boost::filesystem::path& project_file_path, OptionalPresetBundle bundle)
{
    const std::string project_file_name = project_file_path.string();
    try {
        return with_right_handed_instances(load_3mf(project_file_name));
    } catch (const Loaded3MFException& e) {
        if (e.issue.type != Read3mfIssueType::legacy_loader_required)
            throw;
    }
    return with_right_handed_instances(load_legacy_project(project_file_name, bundle));
}

static std::string skipped_painting_warning_text(const Read3mfIssues& issues)
{
    const auto issue_it{std::ranges::find(
        issues.issues,
        Read3mfIssueType::facets_newer_version_skipped,
        &Read3mfIssue::type
    )};
    ASSERT(issue_it != issues.issues.end());

    std::string painting_names;
    for (const Read3mfIssueData& source : issue_it->sources) {
        painting_names += (painting_names.empty() ? "" : ", ") + source.first;
    }

    return fmt::vformat(
        _u8L(
            // TRN {} is a comma-separated list of the skipped painting types
            // (e.g. "fuzzy skin, seam")
            "Some painting in the 3MF file was created with a newer, unsupported version of "
            "PrusaSlicer and was not loaded: {}. The geometry was loaded without it."
        ),
        fmt::make_format_args(painting_names)
    );
}

static tl::expected<ImportedFileData, FileLoadError> read_data_from_file(
    const boost::filesystem::path& input_file_path,
    IMessageDialogProvider* dialog_provider,
    StepImportSettings* step_settings,
    StepLoadingMultiple* step_loading_multiple
)
{
    ImportedFileData ret = {input_file_path.filename().string(), input_file_path};
    std::string path_str = input_file_path.string();
    const bool is_stl = boost::algorithm::iends_with(path_str, ".stl");
    const bool is_3mf = boost::algorithm::iends_with(path_str, ".3mf");
    const bool is_obj = boost::algorithm::iends_with(path_str, ".obj");
    const bool is_svg = boost::algorithm::iends_with(path_str, ".svg");
    const bool is_step = boost::algorithm::iends_with(path_str, ".step") ||
                         boost::algorithm::iends_with(path_str, ".stp");
    if (is_stl || is_obj) {
        auto loaded_mesh = is_stl ? Biz::load_stl(path_str) : Biz::load_obj(path_str);
        if (loaded_mesh) {
            Domain::TriangleMesh mesh = loaded_mesh.value();
            ret.mesh                  = mesh;
            return ret;
        }
        return tl::make_unexpected(FileLoadError::error(loaded_mesh.error()));
    } else if (is_3mf) {
        try {
            Loaded3MF loaded_3mf = load_from_project(input_file_path, std::nullopt);
            if (loaded_3mf.model.objects.empty()) {
                return tl::make_unexpected(FileLoadError::error(
                    fmt::vformat(
                        // TRN {} is the name of the loaded 3MF file
                        _u8L("Model from {} couldn't be read because it's empty."),
                        fmt::make_format_args(ret.file_name)
                    )
                ));
            }

            if (dialog_provider
                && loaded_3mf.issues_map.has_issue(Read3mfIssueType::facets_newer_version_skipped))
            {
                dialog_provider->show_info_dialog(
                    skipped_painting_warning_text(loaded_3mf.issues_map),
                    _u8L("Loading 3MF file")
                );
            }

            ret.model             = loaded_3mf.model;
            ret.file_colors       = loaded_3mf.file_colors;
            ret.geometry_only_3mf = true;
            return ret;
        } catch (const Loaded3MFException& e) {
            return tl::make_unexpected(FileLoadError::error(
                fmt::vformat(
                    // TRN 1st {} is the name of the 3MF file, 2nd {} is the error message
                    _u8L("Failed to load model from 3MF file {}. {}"),
                    fmt::make_format_args(ret.file_name, e.issue.msg)
                )
            ));
        }
    } else if (is_step) {
        std::optional<std::pair<double, double>> step_linear_and_angle_deflections;
        if (step_settings) {
            double linear_precision = step_settings->linear_precision;
            double angle_precision = step_settings->angle_precision;
            bool show_dialog = step_settings->show_dialog;

            // Check if we should skip the dialog because "Apply to all" was clicked on a previous file
            if (step_loading_multiple && step_loading_multiple->dismiss) {
                linear_precision = step_loading_multiple->linear_precision;
                angle_precision = step_loading_multiple->angle_precision;
                show_dialog = false;
            }

            if (show_dialog && dialog_provider != nullptr) {
                auto dialog_result = dialog_provider->show_load_step_dialog(
                    input_file_path.filename().string(),
                    linear_precision,
                    angle_precision,
                    step_loading_multiple != nullptr  // Show "Apply to all" button only when loading multiple files
                );
                if (!dialog_result)
                {
                    // User cancelled the dialog
                    return tl::make_unexpected(FileLoadError::cancelled());
                }

                linear_precision = dialog_result->linear_precision;
                angle_precision = dialog_result->angle_precision;
                if (dialog_result->do_not_show_again) {
                    step_settings->show_dialog = false;
                }
                step_settings->linear_precision = linear_precision;
                step_settings->angle_precision  = angle_precision;
                step_settings->changed          = true;

                // If "Apply to all" was clicked, store the values and suppress dialog for remaining files
                if (dialog_result->apply_to_all && step_loading_multiple) {
                    step_loading_multiple->linear_precision = linear_precision;
                    step_loading_multiple->angle_precision = angle_precision;
                    step_loading_multiple->dismiss = true;
                }
            }

            step_linear_and_angle_deflections = std::make_pair(linear_precision, angle_precision);
        }

        auto out = load_step(input_file_path.string(), step_linear_and_angle_deflections);
        if (out) {
            ret.model = std::move(out.value());
            return ret;
        } else {
            return tl::make_unexpected(FileLoadError::error(out.error()));
        }
    } else if (is_svg) {
        auto result = Biz::load_svg(path_str);
        if (!result) {
            return tl::make_unexpected(FileLoadError::error(result.error()));
        }
        ret.model = std::move(result.value());
        return ret;
    }

    return tl::make_unexpected(FileLoadError::error(_u8L(
        "Unknown file format. Input file must have .stl, .obj, .step/.stp, .svg, .amf(.xml) or extension .3mf(.zip)."
    )));
}

// Loading model from a file, it may be a simple geometry file as STL or OBJ, however it may be a project file as well.
static tl::expected<ImportedFileData, FileLoadError> read_and_process_file(
    const boost::filesystem::path& input_file_path,
    int tool_count,
    IMessageDialogProvider* dialog_provider,
    StepImportSettings* step_settings,
    Answer* answer_convert_from_meters         = nullptr,
    Answer* answer_convert_from_imperial_units = nullptr,
    StepLoadingMultiple* step_loading_multiple = nullptr
)
{
    auto data = read_data_from_file(
        input_file_path,
        dialog_provider,
        step_settings,
        step_loading_multiple
    );
    if (!data) {
        return data;
    }

    const std::string file_name = input_file_path.filename().string();
    if (data.value().model) {
        Model& model = data.value().model.value();
        remove_objects_with_zero_volume(model, file_name, dialog_provider);
    } else if (data.value().mesh) {
        TriangleMesh& mesh = data.value().mesh.value();
        if (has_zero_volume(mesh.stats())) {
            return tl::make_unexpected(FileLoadError::error(
                fmt::vformat(
                    // TRN {} is the name of the loaded file
                    _u8L("Mesh from file {} has zero volume. It will not be loaded."),
                    fmt::make_format_args(file_name)
                )
            ));
        }
        process_mesh(
            data.value(),
            answer_convert_from_meters,
            answer_convert_from_imperial_units,
            dialog_provider
        );
    } else {
        return tl::make_unexpected(FileLoadError::error(_u8L("There is no data for either the mesh or the model.")));
    }

    return data;
}

std::optional<StepImportSettings> load_step_import_settings()
{
    Platform::PlatformServices& platform_services = Platform::PlatformServices::instance();
    if (!platform_services.has_app_config_provider()) {
        return std::nullopt;
    }
    const Platform::IAppConfigProvider& app_config = platform_services.app_config_provider();
    return StepImportSettings{
        .linear_precision = app_config.get_step_linear_precision(),
        .angle_precision  = app_config.get_step_angle_precision(),
        .show_dialog      = app_config.get_show_step_import_parameters()
    };
}

void store_step_import_settings(const StepImportSettings& settings)
{
    Platform::PlatformServices& platform_services = Platform::PlatformServices::instance();
    if (!settings.changed || !platform_services.has_app_config_provider()) {
        return;
    }
    Platform::IAppConfigProvider& app_config = platform_services.app_config_provider();
    if (!settings.show_dialog) {
        app_config.set_show_step_import_parameters(false);
    }
    app_config.set_step_linear_precision(settings.linear_precision);
    app_config.set_step_angle_precision(settings.angle_precision);
}

std::vector<ImportedFileData> read_files_for_import(
    const std::vector<boost::filesystem::path>& input_file_paths,
    int tool_count,
    IMessageDialogProvider* dialog_provider,
    StepImportSettings* step_settings,
    const FileOpen::FileLoadProgressFn& on_progress,
    const ImportOptions& options
)
{
    Answer answer_convert_from_meters         = to_answer(options.convert_units);
    Answer answer_convert_from_imperial_units = to_answer(options.convert_units);
    StepLoadingMultiple step_loading_multiple;

    std::vector<ImportedFileData> ret;
    std::string errors;

    std::unique_ptr<Domain::Model> extra_model;
    {
        // We are offering the option to convert loaded meshes into multi-part objects only
        // if all meshes are loaded from non-project files and
        // the files are intended for multi-tool printers.
        bool can_convert_to_multipart = input_file_paths.size() > 1 && tool_count > 1;
        for (const auto& path : input_file_paths) {
            if (boost::algorithm::iequals(path.extension().string(), ".3mf")) {
                // To avoid mishmash we don't allow to any changes,
                // if we load some 3mf during multiple files import
                can_convert_to_multipart = false;
            }
        }

        // To enable converting loaded meshes into a multi-part object,
        // we need a model containing separate objects based on those meshes.
        if (can_convert_to_multipart)
            extra_model = std::make_unique<Domain::Model>();
    }

    for (size_t file_index = 0; file_index < input_file_paths.size(); ++file_index) {
        const boost::filesystem::path& path = input_file_paths[file_index];
        if (on_progress) {
            on_progress(
                FileOpen::FileLoadStage::Reading,
                {path.filename().string(), file_index, input_file_paths.size()}
            );
        }

        auto data = read_and_process_file(
            path,
            tool_count,
            dialog_provider,
            step_settings,
            &answer_convert_from_meters,
            &answer_convert_from_imperial_units,
            input_file_paths.size() > 1 ? &step_loading_multiple : nullptr
        );

        if (!data) {
            // Only accumulate actual errors, skip if user cancelled
            if (!data.error().user_cancelled) {
                errors += data.error().message + "\n";
            }
        } else if (data.value().model.has_value() && data.value().model->objects.empty()) {
            continue;
        } else {
            if (extra_model && data.value().mesh) {
                ModelObject* new_object = extra_model->add_object();
                new_object->name        = path.filename().string();
                new_object->input_file  = path.string();

                ModelVolume* new_volume = add_volume(new_object, data.value().mesh.value());
                new_volume->source.is_converted_from_inches = data.value().is_converted_from_inches;
                new_volume->source.is_converted_from_meters = data.value().is_converted_from_meters;
            } else {
                ret.emplace_back(data.value());
            }
        }
    }

    if (extra_model) {
        bool convert = false;
        if (extra_model->objects.size() > 1) {
            extra_model->add_default_instances();

            if (options.merge_into_one_object.has_value()) {
                convert = *options.merge_into_one_object;
            } else if (dialog_provider) {
                // Check if the user actually wants to apply the conversion.
                dialog_provider->show_yesno_dialog(
                    _u8L("Multi-part object detected"),
                    _u8L(
                        "Multiple objects were loaded for a multi-material printer.\n"
                        "Instead of considering them as multiple objects, should I consider\n"
                        "these files to represent a single object having multiple parts?"
                    ),
                    [&](bool answer) { convert = answer; }
                );
            }

            if (convert) {
                // Perform a conversion and return processed model
                convert_to_multipart_object(*extra_model);
                ImportedFileData data;
                data.model = *extra_model;
                ret.emplace_back(data);
            }
        }

        if (!convert) {
            // Otherwise we need to return the separate meshes
            for (const ModelObject* object : extra_model->objects) {
                const ModelVolume& volume = *object->volumes.front();

                ImportedFileData data;
                data.file_name                = object->name;
                data.file_path                = object->input_file;
                data.mesh                     = volume.mesh();
                data.is_converted_from_inches = volume.source.is_converted_from_inches;
                data.is_converted_from_meters = volume.source.is_converted_from_meters;
                ret.emplace_back(data);
            }
        }
    }

    if (!errors.empty() && dialog_provider) {
        dialog_provider->show_error_dialog(errors, _u8L("Files import") + ":");
    }

    return ret;
}

namespace {
/// 1-based extruders with their colors.
using ExtruderColors = std::map<int, Domain::ColorRGB>;

/**
 * @brief Replaces the extruders of the volumes and of their painting.
 * @param extruders The new extruder of the extruder i + 1, 0 leaves the volumes and the painting
 *                  without an extruder.
 */
void replace_extruders(Domain::Model& model, const std::vector<int>& extruders)
{
    using Domain::TriangleSelector::TriangleStateType;

    for (ModelObject* object : model.objects) {
        for (ModelVolume* volume : object->volumes) {
            int volume_extruder = 0;
            const std::optional<ConfigItem> item = volume->volume_settings.overrides.get("extruder");
            if (item.has_value() && item->get<int>() > 0) {
                volume_extruder = extruders.at(item->get<int>() - 1);
                if (volume_extruder == 0) {
                    volume->volume_settings.overrides.disable("extruder");
                } else {
                    volume->volume_settings.overrides.set("extruder", volume_extruder);
                }
            }
            if (!volume->is_mm_painted()) {
                continue;
            }
            // Painting with the extruder of the volume is not needed.
            std::map<TriangleStateType, TriangleStateType> painting_remap;
            for (size_t i = 0; i < extruders.size(); ++i) {
                painting_remap.emplace(
                    static_cast<TriangleStateType>(i + 1),
                    static_cast<TriangleStateType>(
                        extruders[i] == volume_extruder ? 0 : extruders[i]
                    )
                );
            }
            Algorithms::TriangleSelector selector(volume->mesh());
            selector.deserialize(volume->mm_segmentation_facets.get_data(), false);
            selector.remap_states(painting_remap);
            volume->mm_segmentation_facets.set_data(selector.serialize());
        }
    }
}

/**
 * @brief Prints the colors of the file with the extruders of the most similar colors. Without any
 * extruder the model is left without colors.
 */
void match_extruders(
    Domain::Model& model,
    const std::vector<Loaded3MF::FileColor>& file_colors,
    const ExtruderColors& extruder_colors
)
{
    if (file_colors.empty()) {
        return;
    }
    std::vector<Domain::ColorRGB> used_colors;
    for (const Loaded3MF::FileColor& file_color : file_colors) {
        if (file_color.used) {
            used_colors.push_back(file_color.color);
        }
    }
    std::vector<int> target_extruders;
    std::vector<Domain::ColorRGB> target_colors;
    for (const auto& [extruder, color] : extruder_colors) {
        target_extruders.push_back(extruder);
        target_colors.push_back(color);
    }
    const std::vector<size_t> matches =
        Algorithms::ColorMatching::match_colors(used_colors, target_colors);

    std::vector<int> extruders(file_colors.size(), 0);
    auto match = matches.begin();
    for (size_t i = 0; i < file_colors.size() && match != matches.end(); ++i) {
        if (file_colors[i].used) {
            extruders[i] = target_extruders[*match++];
        }
    }
    replace_extruders(model, extruders);
}

/**
 * @brief Extruders that may print imported colors: the enabled ones, or all of them when the
 * printer group still has the default ones.
 */
ExtruderColors available_extruders(const Domain::ConfigContainer& printer_group)
{
    const ConfigItem* item = printer_group.project_settings().items.find("extruder_colour");
    if (printer_group.print_technology() != Domain::PrinterTechnology::FFF || item == nullptr) {
        return {};
    }
    const Domain::Preset::SelectedPreset& preset = printer_group.selected_preset();
    const auto colors                            = item->get<std::vector<std::string>>();
    const size_t slot_count =
        std::min(colors.size(), static_cast<size_t>(preset.hw_config.material_slot_count()));

    ExtruderColors result;
    for (size_t slot = 0; slot < slot_count; ++slot) {
        Domain::ColorRGB color;
        if ((preset.enabled_extruders.empty() || preset.is_extruder_enabled(slot))
            && Algorithms::Color::decode_color(colors[slot], color))
        {
            result.emplace(static_cast<int>(slot + 1), color);
        }
    }
    return result;
}
} // namespace

void apply_file_colors(
    const std::vector<Loaded3MF::FileColor>& file_colors,
    Domain::Project& project,
    Domain::ConfigContainer& printer_group
)
{
    ExtruderColors extruder_colors;
    ConfigItem* item = printer_group.project_settings().items.find("extruder_colour");
    if (printer_group.print_technology() == Domain::PrinterTechnology::FFF && item != nullptr) {
        const auto slot_count =
            static_cast<size_t>(printer_group.selected_preset().hw_config.material_slot_count());
        auto colors = item->get<std::vector<std::string>>();
        for (const Loaded3MF::FileColor& file_color : file_colors) {
            const size_t slot = extruder_colors.size();
            if (!file_color.used || slot >= slot_count) {
                continue;
            }
            extruder_colors.emplace(static_cast<int>(slot + 1), file_color.color);
            colors.resize(std::max(colors.size(), slot + 1));
            colors[slot] = Algorithms::Color::encode_color(file_color.color);
        }
        item->set(colors);
    }
    match_extruders(project.model(), file_colors, extruder_colors);
}

static Project convert_to_project(Loaded3MF&& loaded_3mf, IMessageDialogProvider* dialog_provider)
{
    Project project;
    if (loaded_3mf.config_containers_data.empty()) {
        // 3MF file with unavailable configuration (e.g. from BambuStudio, OrcaSlicer).
        // Load only the geometry and the colors.
        if (dialog_provider) {
            dialog_provider->show_info_dialog(
                loaded_3mf.file_colors.empty() ?
                    _u8L(
                        "The 3MF file does not contain PrusaSlicer configuration. "
                        "Only geometry was loaded."
                    ) :
                    _u8L(
                        "The 3MF file does not contain PrusaSlicer configuration. "
                        "Only geometry and colors were loaded."
                    ),
                _u8L("Loading 3MF file")
            );
        }

        project.set_metadata(loaded_3mf.metadata);
        project.set_file_path(loaded_3mf.filepath_3mf);
        project.model() = std::move(loaded_3mf.model);
        return project;
    }

    if (loaded_3mf.config_containers_data.front().preset.hw_config.id.empty()) {
        // If we are here, then legacy project was loaded.
        // Implementation of the config loading is not completed jet, so we can't create a correct project
        if (dialog_provider) {
            dialog_provider->show_info_dialog(
                "Loading legacy 3MF projects is not supported yet.",
                "Load legacy 3mf file."
            );
        }
        return project;
    }

    if (dialog_provider
        && loaded_3mf.issues_map.has_issue(Read3mfIssueType::facets_newer_version_skipped))
    {
        dialog_provider->show_info_dialog(
            skipped_painting_warning_text(loaded_3mf.issues_map),
            _u8L("Loading 3MF file")
        );
    }

    project.set_metadata(loaded_3mf.metadata);
    project.set_file_path(loaded_3mf.filepath_3mf);
    project.model() = std::move(loaded_3mf.model);

    for (const Loaded3MF::ConfigContainerData& cc_data : loaded_3mf.config_containers_data) {
        project.config_containers().emplace_back(std::make_unique<Domain::ConfigContainer>());
        ConfigContainer& cc           = *project.config_containers().back().get();
        auto& mutable_selected_preset = cc.mutable_selected_preset();
        mutable_selected_preset =
            Domain::Preset::SelectedPreset::make(cc_data.preset, cc_data.config_pack);
        cc.physical_printer_selection() = cc_data.physical_printer;

        if (const auto& fdm_config_pack = std::get_if<Domain::ConfigPackFDM>(&cc_data.config_pack)) {
            cc.project_settings() = fdm_config_pack->project;
            if (!cc_data.virtual_extruders_config.virtual_extruders.empty()) {
                cc.virtual_extruders() = Algorithms::VirtualExtruder::compatible_virtual_extruders(
                    Algorithms::VirtualExtruder::normalize_virtual_extruders(
                        cc_data.virtual_extruders_config.virtual_extruders
                    ),
                    static_cast<unsigned int>(cc.selected_preset().hw_config.material_slot_count())
                );
            }
        } else if (const auto& sla_config_pack = std::get_if<Domain::ConfigPackSLA>(&cc_data.config_pack)) {
            cc.sla_project_settings() = sla_config_pack->sla_project_settings;
        } else {
            PANIC("Unhandled variant of config pack");
        }

        // Always add one bed instance.
        cc.set_bed(Scene::get_or_create_bed(project.bed_container(), cc, resources_dir()));
        cc.add_bed_instance();

        for (size_t bed_idx = 0; bed_idx < cc_data.bed_offsets.size(); ++bed_idx) {
            const Vec2d& bed_offset = cc_data.bed_offsets[bed_idx];
            if (bed_idx != 0)
                cc.add_bed_instance();
            cc.bed_instances().back().get()->transformation.set_offset(
                Domain::Vec3d(bed_offset.x(), bed_offset.y(), 0.)
            );
            const auto wipe_tower_it{cc_data.wipe_towers.find(bed_idx)};
            if (wipe_tower_it != cc_data.wipe_towers.end()) {
                cc.bed_instances().back()->wipe_tower = cc_data.wipe_towers.at(bed_idx);
            }
            const auto custom_gcode_it{cc_data.custom_gcodes.find(bed_idx)};
            if (custom_gcode_it != cc_data.custom_gcodes.end()) {
                cc.bed_instances().back()->custom_gcode = custom_gcode_it->second;
            }
        }
    }

    return project;
}

void clear_remote_bed_files(Domain::ConfigPack& config_pack, const Domain::Preset::Bundle& bundle)
{
    ConfigBox* printer = nullptr;
    if (auto* fdm = std::get_if<Domain::ConfigPackFDM>(&config_pack)) {
        printer = &fdm->printer;
    } else if (auto* sla = std::get_if<Domain::ConfigPackSLA>(&config_pack)) {
        printer = &sla->sla_printer_settings;
    }
    if (printer == nullptr) {
        return;
    }

    const auto installed = [&bundle](const std::string& key, const std::string& value)
    {
        for (const auto& printer_presets : bundle.evaluated_presets | std::views::values) {
            for (const Domain::Preset::EvaluatedPrinterPreset& printer_preset : printer_presets) {
                if (printer_preset.preset.origin == Domain::Preset::PresetOrigin::Runtime) {
                    continue;
                }
                const ConstFindResult found = printer_preset.preset.config_box().find(key);
                if (found.item != nullptr && found.item->holds_alternative<std::string>()
                    && found.item->get<std::string>() == value)
                {
                    return true;
                }
            }
        }
        return false;
    };

    for (const std::string key : {"bed_custom_texture", "bed_custom_model"}) {
        for (ConfigItem* item : {printer->items.find(key), printer->overrides.find(key)}) {
            if (item == nullptr || !item->holds_alternative<std::string>()) {
                continue;
            }
            const std::string value = item->get<std::string>();
            if (Utils::is_local_path(value) || installed(key, value)) {
                continue;
            }
            SPDLOG_WARN("Ignoring {} \"{}\" of a project, it is not a local path.", key, value);
            item->set(std::string{});
        }
    }
}

ProjectLoadData load_file_as_project(
    const boost::filesystem::path& project_file_path,
    const Domain::Preset::Bundle& bundle,
    IMessageDialogProvider* dialog_provider,
    const FileOpen::FileLoadProgressFn& on_progress
)
{
    const auto report_stage{
        [&on_progress, payload = FileOpen::FileLoadProgressPayload{project_file_path.filename().string()}](
            FileOpen::FileLoadStage stage
        )
        {
            if (on_progress) {
                on_progress(stage, payload);
            }
        }
    };

    report_stage(FileOpen::FileLoadStage::Reading);
    Loaded3MF loaded_3mf = load_from_project(project_file_path, bundle);
    for (Loaded3MF::ConfigContainerData& cc_data : loaded_3mf.config_containers_data) {
        clear_remote_bed_files(cc_data.config_pack, bundle);
    }

    report_stage(FileOpen::FileLoadStage::Converting);
    if (!loaded_3mf.model.objects.empty()) {
        remove_objects_with_zero_volume(
            loaded_3mf.model,
            project_file_path.filename().string(),
            dialog_provider
        );
    }

    auto vendor_bundles = loaded_3mf.vendor_bundles;
    auto file_colors    = loaded_3mf.file_colors;
    return {convert_to_project(std::move(loaded_3mf), dialog_provider), vendor_bundles, file_colors};
}

namespace {
std::optional<ModelVolume::Source> volume_source_from_file_data(const ImportedFileData& file_data)
{
    if (file_data.file_path.empty()) {
        return std::nullopt;
    }

    return ModelVolume::Source{
        .input_file               = file_data.file_path.string(),
        .object_idx               = 0,
        .volume_idx               = 0,
        .is_converted_from_inches = file_data.is_converted_from_inches,
        .is_converted_from_meters = file_data.is_converted_from_meters
    };
}

void forget_source_paths(ImportedFileData& file_data)
{
    file_data.file_path.clear();
    if (!file_data.model) {
        return;
    }
    for (Domain::ModelObject* object : file_data.model->objects) {
        object->input_file.clear();
        for (Domain::ModelVolume* volume : object->volumes) {
            volume->source.input_file.clear();
            if (volume->emboss_shape && volume->emboss_shape->svg_file) {
                volume->emboss_shape->svg_file->path.clear();
            }
        }
    }
}
} // namespace

ImportToSceneResult add_imported_files_to_scene(
    std::vector<ImportedFileData> data,
    Scene::SceneInteractor& scene_interactor,
    const Domain::Vec2d& bed_center,
    const ImportOptions& options,
    const Domain::ConfigContainer* printer_group
)
{
    ImportToSceneResult result;
    ElementRefs& added_instances = result.instances;
    for (Biz::FileLoadingLogic::ImportedFileData& file_data : data) {
        result.geometry_only_3mf |= file_data.geometry_only_3mf;
        if (options.temporary_sources) {
            forget_source_paths(file_data);
        }

        Domain::BoundingBox3d bbox;
        ElementRefs new_instances;
        using namespace Biz::Algorithms;
        if (file_data.mesh) {
            bbox          = file_data.mesh->bounding_box();
            new_instances = scene_interactor.new_object_from_mesh(
                std::move(file_data.mesh.value()),
                file_data.file_name,
                volume_source_from_file_data(file_data)
            );
        } else if (file_data.model) {
            Domain::Model& model = file_data.model.value();
            match_extruders(
                model,
                file_data.file_colors,
                printer_group != nullptr ? available_extruders(*printer_group) : ExtruderColors{}
            );
            if (model.objects.size() == 1 && model.objects.front()->instances.empty()) {
                Domain::ModelObject* multi_part_object = model.objects.front();
                // add a default instance and center object around origin
                Biz::Algorithms::ModelObject::center_around_origin(*multi_part_object);
                multi_part_object->add_instance();
                bbox = ModelObject::raw_bounding_box(*multi_part_object);
            } else {
                for (const Domain::ModelObject* object : model.objects) {
                    Domain::BoundingBox3d bb = ModelObject::bounding_box_exact(*object);
                    bbox                     = BoundingBox::merge(bbox, bb);
                }
            }

            new_instances = scene_interactor.add_new_objects(model.objects);
        }

        ASSERT(bbox.defined);
        Transform3d xform = Transform3d::Identity();
        xform.translate(-BoundingBox::center(bbox));
        xform.translate(Vec3d(0., 0., BoundingBox::sizes(bbox).z() / 2.));
        xform.translate(Vec3d{bed_center.x(), bed_center.y(), 0});
        scene_interactor.transform_selection(xform.matrix());

        added_instances.insert(added_instances.end(), new_instances.begin(), new_instances.end());
    }

    return result;
}

Domain::ElementRefs add_imported_volumes_to_selected_object(
    std::vector<ImportedFileData> data,
    const Domain::ModelVolumeType& volume_type,
    Scene::SceneInteractor& scene_interactor
)
{
    ElementRefs added_volumes;
    const auto append = [&added_volumes](const ElementRefs& volumes)
    { added_volumes.insert(added_volumes.end(), volumes.begin(), volumes.end()); };

    for (Biz::FileLoadingLogic::ImportedFileData& file_data : data) {
        if (file_data.mesh) {
            append(scene_interactor.add_volume_from_mesh(
                std::move(file_data.mesh.value()),
                volume_type,
                file_data.file_name,
                SquareMatrix4d::Identity(),
                volume_source_from_file_data(file_data)
            ));
        } else if (file_data.model) {
            Domain::Model& model = file_data.model.value();
            match_extruders(model, file_data.file_colors, {});
            if (model.objects.size() == 1 &&
                model.objects.front()->volumes.size() == 1) {
                // Model conatin only one object with one volume(e.g. svg import)
                // Use volume not only TriangleMesh
                Domain::ModelVolume& volume_loaded = *model.objects.front()->volumes.front();
                volume_loaded.set_type(volume_type);
                volume_loaded.name = file_data.file_name;
                append(scene_interactor.add_volume_into_selected_object(volume_loaded));
                continue;
            }
            // Convert objects from the model into separate meshes and add them for selected object
            TriangleMesh mesh;
            for (const ModelObject* object : model.objects) {
                mesh.merge(Biz::Algorithms::ModelObject::mesh(*object));
            }
            append(
                scene_interactor
                    .add_volume_from_mesh(std::move(mesh), volume_type, file_data.file_name)
            );
        }
    }

    return added_volumes;
}

tl::expected<Domain::Model, std::string>
read_model_from_file(const std::string& input_file, IMessageDialogProvider* dialog_provider)
{
    const boost::filesystem::path input_file_path = boost::filesystem::path(input_file);
    std::optional<StepImportSettings> step_settings{load_step_import_settings()};
    tl::expected<ImportedFileData, FileLoadError> processed_file = read_and_process_file(
        input_file_path,
        1,
        dialog_provider,
        step_settings ? &*step_settings : nullptr
    );
    if (step_settings) {
        store_step_import_settings(*step_settings);
    }
    if (!processed_file) {
        const FileLoadError& error = processed_file.error();
        // Convert FileLoadError back to string for the public API
        // If user cancelled, provide a meaningful message
        if (error.user_cancelled) {
            return tl::make_unexpected(_u8L("File loading cancelled by user"));
        }
        return tl::make_unexpected(error.message);
    }

    Domain::Model model;
    if (processed_file.value().model.has_value()) {
        model = std::move(processed_file.value().model.value());
        match_extruders(model, processed_file.value().file_colors, {});
        model.add_default_instances();
    } else if (processed_file.value().mesh.has_value()) {
        ModelObject* new_object = model.add_object();
        new_object->name        = input_file_path.filename().string();
        new_object->input_file  = input_file_path.string();
        ModelVolume* new_volume =
            Algorithms::ModelObject::add_volume(new_object, processed_file.value().mesh.value());
        new_volume->name   = input_file_path.filename().string();
        new_volume->source = volume_source_from_file_data(processed_file.value()).value();
        model.add_default_instances();
    } else {
        return tl::make_unexpected(_u8L("There is no data for either the mesh or the model."));
    }

    return model;
}

void apply_unit_conversion_from_source(TriangleMesh& mesh, const ModelVolume::Source& source)
{
    if (source.is_converted_from_meters) {
        convert_from_meters(mesh);
    } else if (source.is_converted_from_inches) {
        convert_from_imperial_units(mesh);
    }
}

const std::vector<std::string>& get_import_extensions()
{
    static const std::vector<std::string> extensions = {
        ".3mf",
        ".stl",
        ".obj",
        ".svg",
        ".step", ".stp"
    };
    return extensions;
}

bool is_project_file(const std::string& input_file)
{
    return boost::algorithm::iends_with(input_file, ".3mf");
}

bool is_supported_file(const std::string& input_file)
{
    for (const std::string& ext : get_import_extensions()) {
        if (boost::algorithm::iends_with(input_file, ext))
            return true;
    }
    return false;
}

bool is_archive_file(const std::string& input_file)
{
    return boost::algorithm::iends_with(input_file, ".zip");
}

} // namespace Slic3r::Biz::FileLoadingLogic
