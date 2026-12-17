#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <nlohmann/json.hpp>

#include "Slic3r/Biz/FDMResultCache.hpp"
#include "Slic3r/Biz/Mcp/IToolGroup.hpp"
#include "Slic3r/Biz/Mcp/Tool.hpp"
#include "Slic3r/Biz/Platform/ListenerScope.hpp"
#include "Slic3r/Biz/SLAResultCache.hpp"
#include "Slic3r/Biz/StatusCache.hpp"
#include "Slic3r/Domain/SlicingId.hpp"

namespace Slic3r::Biz {
class ProjectInteractor;
} // namespace Slic3r::Biz

namespace Slic3r::App::Mcp {

/**
 * @brief Tools of the main thread that slice a bed and complete their operations from the
 * notifications about the slicing status and the slicing result.
 */
class SlicingToolGroup final :
    public Biz::Mcp::IToolGroup,
    public Biz::IStatusCacheChangedListener,
    public Biz::IFDMResultCacheChangedListener,
    public Biz::ISLAResultCacheChangedListener
{
public:
    explicit SlicingToolGroup(Biz::ProjectInteractor& project_interactor);

    void register_tools(Biz::Mcp::ToolRegistry& tool_registry) override;

    void on_status_cache_status_code_changed(const Domain::SlicingId slicing_id) override;
    void on_status_cache_progress_changed(const Domain::SlicingId slicing_id) override;
    void on_fdm_result_cache_changed(const Domain::SlicingId slicing_id) override;
    void on_sla_result_cache_changed(const Domain::SlicingId& slicing_id) override;

private:
    struct PendingSlice
    {
        Domain::SlicingId slicing_id;
        std::shared_ptr<Biz::Mcp::ToolOperation> tool_operation;
        /// A bed that waits in the queue has the same status as a bed that was not sliced.
        bool was_slicing_seen{false};
    };

    void slice(
        const nlohmann::json& arguments,
        const std::shared_ptr<Biz::Mcp::ToolOperation>& tool_operation
    );

    void cancel_slicing(const Domain::SlicingId slicing_id);

    /**
     * @brief Completes a cancelled operation that joined a slicing and leaves the slicing running.
     */
    void stop_waiting_for_slicing(Biz::Mcp::ToolOperation& tool_operation);

    /**
     * @brief Completes the pending tool operations of a bed whose slicing ended.
     */
    void update_pending_slices(const Domain::SlicingId slicing_id);

    /**
     * @brief Tells how the slicing of a bed ended, or nothing while it still runs.
     */
    std::optional<Biz::Mcp::CallToolResult>
    find_final_result(const PendingSlice& pending_slice) const;

    Biz::ProjectInteractor& m_project_interactor;
    std::vector<PendingSlice> m_pending_slices;

    Biz::ListenerScope<Biz::IStatusCacheChangedListener, Biz::StatusCache, SlicingToolGroup>
        m_status_cache_listener_scope;
    Biz::ListenerScope<Biz::IFDMResultCacheChangedListener, Biz::FDMResultCache, SlicingToolGroup>
        m_result_cache_listener_scope;
    Biz::ListenerScope<Biz::ISLAResultCacheChangedListener, Biz::SLAResultCache, SlicingToolGroup>
        m_sla_result_cache_listener_scope;
};

} // namespace Slic3r::App::Mcp
