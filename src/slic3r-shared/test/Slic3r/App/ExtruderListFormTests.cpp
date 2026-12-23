#include "Slic3r/App/ExtruderListForm.hpp"

#include "Slic3r/App/Mcp/ToolGroupFixture.hpp"
#include "Slic3r/App/Navigator.hpp"
#include "Slic3r/App/Yoga/AbstractButton.hpp"
#include "Slic3r/App/Yoga/TestUtils/YogaComponentFixture.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <iterator>
#include <ranges>
#include <string>
#include <vector>

using namespace Slic3r;
using namespace Slic3r::App;

namespace {

std::vector<Yoga::Item*> find_items(const Yoga::Item& parent, const std::string& name)
{
    std::vector<Yoga::Item*> found;
    for (size_t i = 0; i < parent.object_count(); ++i) {
        Yoga::Item* item = parent.get_item(i);
        if (item == nullptr) {
            continue; // Popups are not items.
        }
        if (item->base_object_name() == name) {
            found.push_back(item);
        }
        std::ranges::copy(find_items(*item, name), std::back_inserter(found));
    }
    return found;
}

struct ExtruderListFormFixture : Mcp::Test::ToolGroupFixture, YogaComponentFixture
{
    ExtruderListFormFixture()
    {
        const auto& items = presets().printer_configs().items();
        for (size_t i = 0; i < items.size() && printer_id.empty(); ++i) {
            const std::string& id = items.at(i).hw_printer_config_id;
            if (workbench.preset_bundle().printer_configs.at(id).material_slot_count() > 1
                && !std::ranges::empty(presets().get_printer_presets(id)))
            {
                printer_id = id;
            }
        }
        REQUIRE_FALSE(printer_id.empty());
        presets().select_printer_config(printer_id);
        undo_provider->snapshot_types.clear();
    }

    Biz::Preset::PresetInteractor& presets()
    {
        return project_interactor.preset_interactor();
    }

    bool is_enabled(size_t slot)
    {
        return presets().selected_printer_preset().is_extruder_enabled(slot);
    }

    ExtruderListForm* add_form(bool in_dialog = false)
    {
        auto* form =
            window->emplace_back<ExtruderListForm>(project_interactor, navigator, in_dialog);
        form->set_width(300.f);
        form->set_editing(true);
        return form;
    }

    static Yoga::AbstractButton* toggle(const ExtruderListForm* form, size_t slot)
    {
        return dynamic_cast<Yoga::AbstractButton*>(
            find_items(*form, "ExtruderEnabledToggle").at(slot)
        );
    }

    void click(const Yoga::Item* item)
    {
        render();
        const Yoga::Vec2f pos = item->get_global_pos();
        simulate_click(pos.x() + item->width() * 0.5f, pos.y() + item->height() * 0.5f);
    }

    size_t snapshot_count() const
    {
        return undo_provider->snapshot_types.size();
    }

    std::string printer_id;
    Navigator navigator;
};

} // namespace

TEST_CASE_METHOD(
    ExtruderListFormFixture,
    "An extruder is enabled and disabled by its toggle",
    "[extruder_list]"
)
{
    ExtruderListForm* form  = add_form();
    ExtruderListForm* other = add_form();
    REQUIRE_FALSE(is_enabled(1));

    click(toggle(form, 1));
    CHECK(is_enabled(0));
    CHECK(is_enabled(1));
    CHECK(snapshot_count() == 1);
    CHECK(toggle(form, 1)->is_self_visible());
    CHECK(toggle(other, 1)->checked());

    click(toggle(form, 1));
    CHECK_FALSE(is_enabled(1));
    CHECK(snapshot_count() == 2);
    CHECK_FALSE(toggle(other, 1)->checked());
}

TEST_CASE_METHOD(
    ExtruderListFormFixture,
    "Disabling the last extruder waits for another one",
    "[extruder_list]"
)
{
    ExtruderListForm* form = add_form();

    click(toggle(form, 0));
    CHECK(is_enabled(0));
    CHECK_FALSE(toggle(form, 0)->checked());

    click(toggle(form, 0));
    CHECK(is_enabled(0));
    CHECK(toggle(form, 0)->checked());
    CHECK(snapshot_count() == 0);
}

TEST_CASE_METHOD(
    ExtruderListFormFixture,
    "Selecting the same printer again keeps the enabled extruders",
    "[extruder_list]"
)
{
    ExtruderListForm* form = add_form();
    click(toggle(form, 1));
    REQUIRE(is_enabled(1));

    presets().select_printer_config(printer_id);

    CHECK(is_enabled(1));
    CHECK(snapshot_count() == 1);
}

TEST_CASE_METHOD(
    ExtruderListFormFixture,
    "Extruders edited in a dialog wait for the confirmation",
    "[extruder_list]"
)
{
    ExtruderListForm* form = add_form(true);

    click(toggle(form, 1));
    CHECK_FALSE(is_enabled(1));
    CHECK(snapshot_count() == 0);

    click(find_items(*form, "ConfirmExtrudersButton").front());
    CHECK(is_enabled(1));
    CHECK(snapshot_count() == 1);
}
