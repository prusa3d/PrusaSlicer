#pragma once

#include "Slic3r/App/AppConfigInteractor.hpp"
#include "Slic3r/App/IAppConfigChangedListener.hpp"
#include "Slic3r/App/Yoga/Dialog.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"

#include <string>
#include <vector>

namespace Slic3r::App::Yoga {
class ScrollArea;
class StackLayout;
class Text;
} // namespace Slic3r::App::Yoga

namespace Slic3r::App {

class Navigator;

/**
 * @brief Modal dialog ModalDialog::About with two tabs. The first tab shows the application
 * logo, name, version and build information together with the warranty notice and the authors.
 * The second tab lists the copyrights of the third-party libraries. The footer with the
 * copyright and the buttons is shared by both tabs.
 */
class AboutDialog : public Yoga::Dialog, public IAppConfigChangedListener
{
public:
    explicit AboutDialog(Navigator& navigator);

    void on_app_config_changed(const std::string& key) override;

protected:
    void on_tab_selected(int current_index) override;
    void close_action() override;

private:
    void build_about_page();
    void build_header();
    void build_warranty();
    void build_authors();
    void build_libraries_page();
    void build_footer();

    /**
     * @brief Appends a less important text, which is smaller and uses the secondary text color
     */
    Yoga::Text* append_small_text(Yoga::Item* parent, const std::string& text);
    /**
     * @brief Appends a hyperlink which is a part of a text, it opens the url in the web browser
     * and shows the url as its tooltip
     */
    Yoga::LayoutButton* append_web_link(
        Yoga::Item* parent,
        const std::string& label,
        const std::string& url
    );

    /**
     * @brief The links open the web browser, so they follow the hyperlink preference
     */
    void update_links_enabled();

private:
    Navigator& m_navigator;

    Biz::ListenerScope<IAppConfigChangedListener, AppConfigInteractor, AboutDialog>
        m_app_config_changed_listener_scope;

    Yoga::StackLayout* m_stack_layout{nullptr};
    Yoga::Item* m_about_page{nullptr};
    Yoga::ScrollArea* m_libraries_scroll_area{nullptr};
    Yoga::Text* m_libraries_introduction{nullptr};
    std::vector<Yoga::LayoutButton*> m_web_links;
};

} // namespace Slic3r::App
