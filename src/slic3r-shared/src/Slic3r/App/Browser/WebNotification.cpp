#include "Slic3r/App/Browser/WebNotification.hpp"

#include "Slic3r/App/Theme.hpp"
#include "Slic3r/Biz/JsonForScript.hpp"

#include <fmt/format.h>
#include <nlohmann/json.hpp>

namespace Slic3r::App::Browser {

namespace {

constexpr float FIGMA_FONT_SIZE_PT = 11.f;
constexpr float PIXELS_PER_POINT   = 1.3333f;

constexpr const char* NOTIFICATION_SCRIPT = R"js(
(function (cfg) {
    const HOST_ID = 'slic3r-pop-notification';
    const DISMISS_EVENT = 'slic3r-pop-notification-dismiss';
    const FAMILY = "system-ui, -apple-system, 'Segoe UI', sans-serif";
    const SVG_NS = 'http://www.w3.org/2000/svg';
    const FALLBACK_LINE_RATIO = 1.21;

    const scale = cfg.scale;
    const px = function (value) { return value + 'px'; };
    const fpx = function (value) { return px(value * scale); };
    const element = function (css) {
        const result = document.createElement('div');
        result.style.cssText = 'box-sizing:border-box;' + css;
        return result;
    };

    const previous = document.getElementById(HOST_ID);
    if (previous) {
        previous.dispatchEvent(new Event(DISMISS_EVENT));
        previous.remove();
    }

    const edge = 10 + 5 * scale;
    const host = document.createElement('div');
    host.id = HOST_ID;
    host.style.cssText = 'all:initial;position:fixed;z-index:2147483647;'
        + 'right:' + px(edge) + ';bottom:' + px(edge) + ';';
    const root = host.attachShadow({mode: 'closed'});

    const box = element(
        'display:flex;flex-direction:column;'
        + 'width:' + px(Math.min(400 - 10 * scale, 400 * scale)) + ';'
        + 'max-width:calc(100vw - ' + px(2 * edge) + ');'
        + 'max-height:' + fpx(160) + ';'
        + 'padding:' + fpx(10) + ' ' + fpx(16) + ';'
        + 'border-radius:5px;'
        + 'background:' + cfg.background + ';color:' + cfg.textColor + ';'
        + 'font-family:' + FAMILY + ';font-weight:400;font-style:normal;'
        + 'text-align:left;cursor:default;-webkit-user-select:none;user-select:none;'
        + (cfg.text ? '' : 'min-height:' + fpx(40) + ';justify-content:center;')
    );

    const topRow = element('display:flex;flex-direction:row;align-items:center;flex:0 0 auto;width:100%;');
    const header = element(
        'flex:1 1 auto;min-width:0;margin:' + fpx(5) + ' 0;font-weight:700;'
        + 'white-space:nowrap;overflow:hidden;text-overflow:ellipsis;'
    );
    header.textContent = cfg.header;

    const closeButton = element(
        'flex:0 0 auto;width:' + fpx(16) + ';height:' + fpx(16) + ';'
        + 'margin-left:' + fpx(10) + ';cursor:pointer;'
    );
    const cross = document.createElementNS(SVG_NS, 'svg');
    cross.setAttribute('viewBox', '0 0 16 16');
    cross.setAttribute('width', '100%');
    cross.setAttribute('height', '100%');
    cross.style.display = 'block';
    [[15, 1, 1, 15], [1, 1, 15, 15]].forEach(function (points) {
        const line = document.createElementNS(SVG_NS, 'line');
        line.setAttribute('x1', points[0]);
        line.setAttribute('y1', points[1]);
        line.setAttribute('x2', points[2]);
        line.setAttribute('y2', points[3]);
        line.setAttribute('fill', 'none');
        line.setAttribute('stroke', '#808080');
        line.setAttribute('stroke-width', '2');
        line.setAttribute('stroke-linecap', 'round');
        cross.appendChild(line);
    });
    closeButton.appendChild(cross);

    topRow.appendChild(header);
    topRow.appendChild(closeButton);
    box.appendChild(topRow);

    let text = null;
    if (cfg.text) {
        const scroll = element(
            'flex:1 1 auto;min-height:0;overflow-y:auto;'
            + 'margin:0 ' + fpx(-10) + ' ' + fpx(10) + ' 0;padding-right:' + fpx(10) + ';'
        );
        text = element('white-space:pre-wrap;overflow-wrap:anywhere;');
        text.textContent = cfg.text;
        scroll.appendChild(text);
        box.appendChild(scroll);
    }

    const lineRatio = function (weight) {
        const context = document.createElement('canvas').getContext('2d');
        if (!context) {
            return FALLBACK_LINE_RATIO;
        }
        context.font = weight + ' 100px ' + FAMILY;
        const metrics = context.measureText('Hg');
        const height = metrics.fontBoundingBoxAscent + metrics.fontBoundingBoxDescent;
        return height > 0 ? height / 100 : FALLBACK_LINE_RATIO;
    };
    const fit = function (target, weight) {
        target.style.fontSize = px(cfg.fontSize / lineRatio(weight));
        target.style.lineHeight = px(cfg.fontSize);
    };
    fit(header, '700');
    if (text) {
        fit(text, '400');
    }

    let timer = 0;
    const dismiss = function () {
        clearTimeout(timer);
        host.remove();
    };
    closeButton.addEventListener('click', dismiss);
    host.addEventListener(DISMISS_EVENT, dismiss);
    if (cfg.timeoutMs > 0) {
        timer = setTimeout(dismiss, cfg.timeoutMs);
    }

    root.appendChild(box);
    (document.body || document.documentElement).appendChild(host);
}))js";

std::string css_color(const Domain::ColorRGBA& color)
{
    const auto channel = [](float value) { return static_cast<int>(value * 255.f + 0.5f); };
    return fmt::format("rgb({}, {}, {})", channel(color.r()), channel(color.g()), channel(color.b()));
}

} // namespace

WebNotificationStyle make_web_notification_style(const Theme& theme, int font_size_pt)
{
    return WebNotificationStyle{
        .background_color = css_color(theme.color(Platform::Color::WindowBg)),
        .text_color       = css_color(theme.color(Platform::Color::Text)),
        .font_size_pt     = font_size_pt,
    };
}

std::string web_notification_script(
    const WebNotificationContent& content,
    const WebNotificationStyle& style
)
{
    const float font_size_pt = static_cast<float>(style.font_size_pt);
    const nlohmann::json config{
        {"header", content.header},
        {"text", content.text},
        {"timeoutMs", std::chrono::duration_cast<std::chrono::milliseconds>(content.timeout).count()},
        {"background", style.background_color},
        {"textColor", style.text_color},
        {"scale", font_size_pt / FIGMA_FONT_SIZE_PT},
        {"fontSize", font_size_pt * PIXELS_PER_POINT},
    };
    return std::string(NOTIFICATION_SCRIPT) + "(" + Biz::json_for_script(config) + ");";
}

} // namespace Slic3r::App::Browser
