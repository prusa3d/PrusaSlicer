#pragma once

#include "Slic3r/App/Yoga/Item.hpp"
#include "Slic3r/App/Yoga/RevertableControl.hpp"
#include "Slic3r/App/Render/ImguiTypes.hpp"

#include <optional>
#include <vector>

namespace Slic3r::App::Yoga {

class ContextPopup;
class Icon;
class InputText;
class RectangleButton;
class ScrollArea;
class Text;
class Tooltip;
class Validator;

class ComboBox : public Yoga::Item, public Yoga::RevertableControl
{
public:
    struct Callbacks
    {
        /**
         * @brief text_edited is fired only after editing is finished (e.g. Enter/ESC or item lost
         * it's focus) This is due to optional validator which is invoked just before this callback
         */
        std::function<void()> text_edited{nullptr};
        std::function<void(int index)> selection_changed{nullptr};
    };

    using ItemFactory = std::function<ItemPtr(int index, bool main_item)>;

    explicit ComboBox(const std::string& name = {});
    ComboBox(std::initializer_list<std::string> items = {}, const std::string& name = {});

    template <std::ranges::range Container>
        requires std::convertible_to<std::ranges::range_value_t<Container>, std::string>
    ComboBox(Container&& data, const std::string& name = {}) : ComboBox(name)
    {
        if constexpr (std::is_rvalue_reference_v<Container&&>) {
            m_items.insert(
                m_items.end(),
                std::make_move_iterator(std::begin(data)),
                std::make_move_iterator(std::end(data))
            );
        } else {
            m_items.insert(m_items.end(), std::begin(data), std::end(data));
        }
        set_current_index(0);
    }

    ~ComboBox();

    void style_node() override;
    void render(const Vec2f& pos, const Vec2f& size) override;

    Callbacks& callbacks();

    Tooltip& tooltip();

    const std::vector<std::string>& items() const;
    void set_items(const std::vector<std::string>& items);
    /// @brief Number each item stands for. Orders the items for the mouse wheel; a selected item
    /// shows its own text while the validator gets the number.
    void set_item_numbers(std::vector<double> numbers);

    /// @brief Builds the content of the list item at index; the main item shows the content of
    /// the current index, built with main_item set. Without a factory the items are shown as
    /// text. A list item with disabled content cannot be picked.
    void set_item_factory(ItemFactory item_factory);
    /// @brief Replaces the content of the main item (e.g. "Mixed"); nullptr restores it.
    void set_override_item(ItemPtr item);
    /// @return true while an override item or an override label replaces the current item
    bool overridden() const;
    /// @return list item at index while the list is open, nullptr otherwise
    Item* item_at(int index) const;
    bool list_open() const;

    /// @brief Number of list items shown before the list starts to scroll; 0 shows all of them.
    int max_list_items() const;
    void set_max_list_items(int max_list_items);

    bool wheel_enabled() const;
    void set_wheel_enabled(bool wheel_enabled);

    int current_index() const;
    void set_current_index(int current_index);
    std::string current_label() const;
    /**
     * @note this seter can only be used for editable comboboxes, otherwise use set_current_index
     * @param number numeric position of the label, selects the item with the same number
     */
    void set_current_label(const std::string& current_label, std::optional<double> number = {});

    bool editable() const;
    void set_editable(bool editable);

    Validator* validator() const;
    void set_validator(std::unique_ptr<Validator> validator);

    void set_default(int default_index);
    bool is_changed_value() const override;
    void reset() override;

    const std::string& override_label() const;
    void set_override_label(const std::string& override_label);

    Render::ImguiFontType label_font_type() const;
    void set_label_font_type(Render::ImguiFontType label_font_type);

    const ImColor& label_color() const;
    void set_label_color(const ImColor& label_color);

protected:
    void visible_updated_internal() override;
    /// @brief To be called after m_items is changed directly.
    void items_changed();

private:
    int wheel_index(int step) const;
    bool item_enabled(int index) const;
    std::optional<double> item_number(int index) const;
    void show_label(const std::string& label);
    void select(int index);
    void open_list();
    void rebuild_list();
    void clear_list();
    void place_list();
    void update_main_item();
    void update_checked_item();
    void set_hovered(bool hovered);

protected:
    std::vector<std::string> m_items;

    Tooltip* m_tooltip = nullptr;

private:
    Callbacks m_callbacks;
    ItemFactory m_item_factory;

    RectangleButton* m_main = nullptr;
    Item* m_main_content    = nullptr;
    Text* m_label           = nullptr;
    Item* m_factory_item    = nullptr;
    Item* m_override_item   = nullptr;
    InputText* m_input      = nullptr;
    Icon* m_caret           = nullptr;
    ContextPopup* m_popup   = nullptr;
    ScrollArea* m_list      = nullptr;
    std::vector<RectangleButton*> m_list_items;

    int m_current_index = 0;
    std::vector<double> m_item_numbers;
    std::optional<double> m_current_number;
    int m_default_index = 0;
    std::string m_current_label;
    int m_max_list_items = 12;
    bool m_editable      = false;
    std::unique_ptr<Validator> m_validator;
    bool m_edited     = false;
    bool m_hovered    = false;
    bool m_list_open  = false;
    bool m_list_dirty = false;
    std::string m_override_label;
    Render::ImguiFontType m_label_font_type = Render::ImguiFontType::Regular;
    ImColor m_label_color;
    bool m_wheel_enabled{true};
};

} // namespace Slic3r::App::Yoga
