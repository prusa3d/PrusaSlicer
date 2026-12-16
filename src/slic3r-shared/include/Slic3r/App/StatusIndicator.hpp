#pragma once

#include "Slic3r/App/Yoga/Item.hpp"

#include <optional>

namespace Slic3r::App {

/**
 * @brief Decorative triangle in the top-right corner of its parent.
 */
class StatusIndicator : public Yoga::Item
{
public:
    enum class Status
    {
        Success,
        Warning
    };

    StatusIndicator();

    void render(const Yoga::Vec2f& pos, const Yoga::Vec2f& size) override;

    /// @brief Shows the triangle in the colour of @p status, hides it when empty.
    void set_status(std::optional<Status> status);
    std::optional<Status> status() const;

private:
    std::optional<Status> m_status;
};

} // namespace Slic3r::App
