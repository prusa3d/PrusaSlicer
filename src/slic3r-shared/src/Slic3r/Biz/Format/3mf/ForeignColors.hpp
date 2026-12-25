#pragma once

#include "Model3mf.hpp"
#include "ModelMap.hpp"

#include "Slic3r/Biz/Algorithms/ZipArchive.hpp"
#include "Slic3r/Biz/Format/ResultLoad3mf.hpp"
#include "Slic3r/Domain/Color.hpp"

#include <string>
#include <unordered_map>
#include <vector>

namespace Slic3r::Biz::Format {

/**
 * @brief Colors of a 3MF that is not a PrusaSlicer project, applied while its model is built.
 *
 * All colors of the file form one palette. The color i of the palette is the extruder i + 1 of the
 * volumes and the state i + 1 of their painting, no matter which printer is going to be used.
 *
 * The palette is taken from the filaments and from "paint_color" of the triangles in the files of
 * BambuStudio and OrcaSlicer, otherwise from the materials of the triangles and objects
 * (<basematerials> and <m:colorgroup>). A file with a single color is loaded without colors, the
 * color distinguishes nothing.
 */
class ForeignColors
{
public:
    ForeignColors(Algorithms::ZipArchive& archive, const LoadedModel& loaded_model);

    /**
     * @brief Assigns the extruder and the painting to the volume with the mesh of the object.
     * @param materials Materials of the .model file the object is from.
     */
    void apply(
        const format_3MF::CT_Object& object,
        const format_3MF::CT_BaseMaterials& materials,
        ModelVolume& volume
    ) const;

    /**
     * @brief Assigns the extruder of the object to its volumes without an own one.
     */
    void apply_to_objects(const BuildMap& build) const;

    /**
     * @return The palette with the flags of the colors used by the model, empty without colors.
     */
    std::vector<Loaded3MF::FileColor> palette(const Domain::Model& model) const;

private:
    using ExtruderOfId = std::unordered_map<format_3MF::ST_ResourceID, int>;

    void read_filaments(Algorithms::ZipArchive& archive);
    void add_materials(const format_3MF::CT_BaseMaterials& materials);
    void apply_materials(
        const format_3MF::CT_Object& object,
        const format_3MF::CT_BaseMaterials& materials,
        ModelVolume& volume
    ) const;
    int extruder_of(const format_3MF::ST_ColorValue& color) const;

    std::vector<Domain::ColorRGB> m_colors;
    std::unordered_map<unsigned int, int> m_extruder_of_material_color; ///< key is 0xRRGGBB
    bool m_has_filaments{false};
    ExtruderOfId m_object_extruders; ///< from the filaments
    ExtruderOfId m_part_extruders; ///< from the filaments
};

} // namespace Slic3r::Biz::Format
