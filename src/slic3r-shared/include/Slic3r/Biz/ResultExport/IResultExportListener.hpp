#pragma once

#include <cstddef>
#include <string>

#include <boost/filesystem/path.hpp>

namespace Slic3r::Biz::ResultExport {

/**
 * @brief Tells how an export of a slicing result to a file goes on. The job of an upload to
 * PrusaLink is not reported.
 */
class IResultExportListener
{
public:
    virtual ~IResultExportListener() = default;

    /**
     * @brief The exported data are ready and the job that delivers them to the destination started.
     *
     * @param job_id Id of the job, as it is in the payload of its progress.
     */
    virtual void on_result_export_job_started(
        const boost::filesystem::path& destination_path,
        std::size_t job_id
    )
    {}

    /**
     * @brief The exported data could not be prepared, so no job started.
     */
    virtual void on_result_export_failed(
        const boost::filesystem::path& destination_path,
        const std::string& message
    )
    {}
};

} // namespace Slic3r::Biz::ResultExport
