#pragma once

#include "Slic3r/Domain/SelectionId.hpp"

#include <string>

#include <boost/filesystem/path.hpp>
#include <tl/expected.hpp>

namespace Slic3r::Biz {
class IMessageDialogProvider;
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App {

struct ThumbnailStore;

class ProjectSaver
{
public:
    ProjectSaver(Biz::ProjectInteractor& project_interactor, ThumbnailStore& thumbnail_store);

    [[nodiscard]] bool save_project(Domain::SelectionId project_id);
    [[nodiscard]] bool save_selected_project();

    [[nodiscard]] bool save_project_as(Domain::SelectionId project_id);
    [[nodiscard]] bool save_selected_project_as();

    [[nodiscard]] bool save_unsaved_projects();

    /**
     * @brief Saves the project to the given file and asks the given provider if needed.
     *
     * @param dialog_provider With null nothing is asked and the original SVG files are stored
     * with their local paths, so they stay editable.
     * @return The reason when the file could not be written.
     */
    [[nodiscard]] tl::expected<void, std::string> save_project_to(
        Domain::SelectionId project_id,
        const boost::filesystem::path& path,
        Biz::IMessageDialogProvider* dialog_provider
    );

private:
    [[nodiscard]] bool save_project_internal(Domain::SelectionId project_id, const boost::filesystem::path& path);

private:
    Biz::ProjectInteractor& m_project_interactor;
    ThumbnailStore& m_thumbnail_store;
};

} // namespace Slic3r::App
