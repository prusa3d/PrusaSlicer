#pragma once

#include <chrono>
#include <functional>
#include <string>

namespace Slic3r::App {
class Theme;
}

namespace Slic3r::App::Browser {

/**
 * @brief What a notification drawn inside a web page needs to look like the notifications of the
 * app (PopNotificationView), which are not visible while a web view tab is shown.
 */
struct WebNotificationStyle
{
    std::string background_color;
    std::string text_color;
    int font_size_pt{11};
};

using WebNotificationStyleProvider = std::function<WebNotificationStyle()>;

struct WebNotificationContent
{
    std::string header;
    std::string text;
    std::chrono::seconds timeout{0};
};

WebNotificationStyle make_web_notification_style(const Theme& theme, int font_size_pt);

std::string web_notification_script(
    const WebNotificationContent& content,
    const WebNotificationStyle& style
);

} // namespace Slic3r::App::Browser
