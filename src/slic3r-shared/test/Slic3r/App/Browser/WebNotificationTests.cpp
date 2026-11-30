#include "Slic3r/App/Browser/WebNotification.hpp"

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <string>

using Slic3r::App::Browser::WebNotificationContent;
using Slic3r::App::Browser::WebNotificationStyle;
using Slic3r::App::Browser::web_notification_script;

namespace {

bool contains(const std::string& text, const std::string& part)
{
    return text.find(part) != std::string::npos;
}

} // namespace

TEST_CASE("A web notification script carries its texts as script literals", "[web-notification]")
{
    const WebNotificationContent content{
        .header  = "Downloading...",
        .text    = "a\"b'</script>\n.bgcode",
        .timeout = std::chrono::seconds(10),
    };
    const WebNotificationStyle style{
        .background_color = "rgb(27, 27, 27)",
        .text_color       = "rgb(230, 230, 230)",
        .font_size_pt     = 11,
    };

    const std::string script = web_notification_script(content, style);

    const std::string header     = R"("header":"Downloading...")";
    const std::string text       = R"("text":"a\"b'</script>\n.bgcode")";
    const std::string timeout    = R"("timeoutMs":10000)";
    const std::string background = R"json("background":"rgb(27, 27, 27)")json";
    const std::string text_color = R"json("textColor":"rgb(230, 230, 230)")json";
    const std::string scale      = R"("scale":1.0)";
    CHECK(contains(script, header));
    CHECK(contains(script, text));
    CHECK(contains(script, timeout));
    CHECK(contains(script, background));
    CHECK(contains(script, text_color));
    CHECK(contains(script, scale));
}

TEST_CASE("A web notification scales with the font size of the app", "[web-notification]")
{
    WebNotificationStyle style;
    style.font_size_pt = 22;

    const std::string script = web_notification_script({.header = "Header"}, style);

    const std::string scale   = R"("scale":2.0)";
    const std::string timeout = R"("timeoutMs":0)";
    CHECK(contains(script, scale));
    CHECK(contains(script, timeout));
}
