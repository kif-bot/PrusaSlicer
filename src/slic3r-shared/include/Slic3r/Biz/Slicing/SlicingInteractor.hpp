#pragma once

#include <map>
#include <string>
#include <boost/functional/hash.hpp>

#include <Slic3r/Domain/SelectionId.hpp>
#include <Slic3r/Biz/Platform/ListenerList.hpp>
#include <Slic3r/Biz/Platform/IMainThreadDispatcher.hpp>
#include <Slic3r/Biz/ISelectedProjectChangedListener.hpp>
#include <Slic3r/Biz/Platform/PlatformServices.hpp>
#include <Slic3r/Domain/ConfigContainer.hpp>
#include <Slic3r/Biz/Platform/WithListeners.hpp>

#include "BackgroundProcess.hpp"
#include "IPostProcessPlanResolver.hpp"
#include "libslic3r/IThumbnailImageGenerator.hpp"

namespace Slic3r::Biz::Slicing {
class PostProcessHookSlot;
} // namespace Slic3r::Biz::Slicing

namespace Slic3r::Biz::Slicing::Sla {
struct Object;
} // namespace Slic3r::Biz::Slicing::Sla

namespace Slic3r::Biz::Slicing {
struct SLAResult;

class ISlicingListener
{
public:
    virtual ~ISlicingListener() = default;
};

class IFDMResultListener : public ISlicingListener
{
public:
    virtual void on_fdm_result_changed(FDMResult&&, const Domain::SlicingId) = 0;
};

class ISLAResultListener : public ISlicingListener
{
public:
    virtual void on_sla_result_changed(const Domain::SlicingId&, SLAResult&&) = 0;
};

class ISLAObjectListener : public ISlicingListener
{
public:
    virtual void on_sla_object_changed(const Domain::SlicingId&, Sla::Object&&) = 0;
    virtual void on_remove_bed(const Domain::SlicingId&)                        = 0;
};

class IGeneratedSupportPointsListener : public ISlicingListener
{
public:
    virtual void on_generated_support_points_changed(
        GeneratedSupportPointsSnapshot&&,
        const Domain::SlicingId
    ) = 0;
};

struct IStatusListener : ISlicingListener
{
    virtual void on_status_changed(const StatusUpdate, const Domain::SlicingId) = 0;
};

struct IWipeTowerGeometryListener : ISlicingListener
{
    virtual void on_wipe_tower_geometry_changed(Slicing::OptWipeTowerGeometry, const Domain::SlicingId) = 0;
};

struct IBackgroundProcessStateListener : ISlicingListener
{
    virtual void on_background_process_state_changed(const Domain::SlicingId) = 0;
};

struct UpdateRequest
{
    std::reference_wrapper<Domain::Model> model;
    Domain::ProjectMetadata project_metadata;
    Domain::Preset::SelectedPresetMetadata preset_metadata;
    Domain::ConfigPack config;
    std::reference_wrapper<const Domain::BedInstance> bed;
    Domain::PostProcessPlan post_process_plan;
};

struct SlicingRequest
{
    Domain::SlicingId id;
    std::optional<SliceUntilStep> slice_until_step = std::nullopt;
};

/** @brief This is a fatal exception and the backend might be in invalid state after it.
 *  It is expected that the program will gracefully terminate! */
struct FatalSlicingError : public std::runtime_error {
    using std::runtime_error::runtime_error;
};

class SlicingInteractor :
    public ISelectedProjectChangedListener,
    public IProcessCallbacks,
    public WithListeners<IStatusListener, IWipeTowerGeometryListener, IBackgroundProcessStateListener>,
    public WithListener<
        IFDMResultListener,
        ISLAResultListener,
        ISLAObjectListener,
        IGeneratedSupportPointsListener>
{
public:
    /**
     * @param post_process_hook Runs the G-code post-processors of the FDM plates.
     * @param post_process_plan_resolver Resolves the post-processors of the configuration of an
     * FDM plate; without it no post-processors run.
     */
    SlicingInteractor(
        Platform::IMainThreadDispatcher& dispatcher,
        IThumbnailImageGenerator& thumbnail_image_generator,
        std::shared_ptr<const GCode::IPostProcessHook> post_process_hook           = nullptr,
        std::shared_ptr<const IPostProcessPlanResolver> post_process_plan_resolver = nullptr
    );
    ~SlicingInteractor();

    /* WARNING!
     * Update won't be performed immediately if the background process is running. Rather, the
     * process will be signaled to stop and the update scheduled after the stop happens. This means
     * that model and config references must be valid as long as the process exists! After the process
     * is removed (using remove_process) the validity of the references is no longer required.*/
    void update_process(
        Domain::Model& model,
        const Domain::ProjectMetadata& project_metadata,
        const Domain::Preset::SelectedPresetMetadata& preset_metadata,
        const Domain::ConfigPack& config,
        const Domain::BedInstance& bed
    );

    /**
     * @brief Sets how the G-code post-processors of the FDM plates are resolved and run, for the
     * processes which exist already too. Without a resolver no post-processors run; a plan with
     * post-processors but no hook fails the G-code export. The caller then re-pushes the plates
     * (refresh_post_process_plan()).
     */
    void set_post_processing(
        std::shared_ptr<const GCode::IPostProcessHook> post_process_hook,
        std::shared_ptr<const IPostProcessPlanResolver> post_process_plan_resolver
    );

    /**
     * @brief Resolves the post-processors of an existing process of a bed of a project (the
     * selected one or another open one) again, e.g. after the plugins changed, and updates the
     * process like update_process() if its plan changed.
     */
    void refresh_post_process_plan(
        Domain::SelectionId project_id,
        Domain::Model& model,
        const Domain::ProjectMetadata& project_metadata,
        const Domain::Preset::SelectedPresetMetadata& preset_metadata,
        const Domain::ConfigPack& config,
        const Domain::BedInstance& bed
    );

    /**
     * @brief Whether an existing process of a bed was last updated with another physical printer
     * name than @p physical_printer_name, see refresh_physical_printer_name().
     */
    bool physical_printer_name_changed(
        const Domain::SlicingId& id,
        const std::string& physical_printer_name
    ) const;

    /**
     * @brief Updates an existing process of a bed of a project like update_process() if the
     * physical printer name of @p preset_metadata differs from the one it was last updated with
     * and a custom G-code template of @p config uses it. Otherwise only remembers the name: as in
     * PrusaSlicer 2.x (prusa3d/PrusaSlicer#8800), another physical printer of the same printer
     * preset keeps the result and does not stop the slicing.
     */
    void refresh_physical_printer_name(
        Domain::SelectionId project_id,
        Domain::Model& model,
        const Domain::ProjectMetadata& project_metadata,
        const Domain::Preset::SelectedPresetMetadata& preset_metadata,
        const Domain::ConfigPack& config,
        const Domain::BedInstance& bed
    );

    /* Blocks the UI thread if the process is running! */
    void remove_bed(const Domain::SelectionId bed_instance_id);
    void slice_bed(
        const Domain::SlicingId slicing_id,
        std::optional<SliceUntilStep> slice_until_step = std::nullopt
    );
    void stop_slicing_bed(const Domain::SlicingId slicing_id);
    void slice_all();
    void stop_all();
    void enable_auto_slicing(Domain::SlicingId slicing_id);
    void disable_auto_slicing();

    void on_selected_project_changed(size_t index) override;

    void on_fdm_result(FDMResult&&, Domain::SlicingId) override;
    void on_sla_result(const Domain::SlicingId&, SLAResult&&) override;
    void on_sla_object(const Domain::SlicingId&, Sla::Object&&) override;
    void on_status(const StatusUpdate, Domain::SlicingId) override;
    void on_wipe_tower_geometry(Slicing::OptWipeTowerGeometry&& wipe_tower_geometry, const Domain::SlicingId id) override;
    void on_generated_support_points(
        GeneratedSupportPointsSnapshot&& generated_support_points,
        const Domain::SlicingId id
    ) override;
    StatusCode get_status(const Domain::SlicingId id) const override;

    [[nodiscard]] const BackgroundProcessState*
    find_process_state(const Domain::SlicingId id) const;

private:
    Domain::SlicingId get_process_id(const Domain::SelectionId bed_instance_id) const;

    void process_slicing_queue();
    void process_update_requests();
    // Tells the listeners that nothing the process of the bed produced is valid any more.
    void notify_bed_outputs_cleared(const Domain::SlicingId& id);
    void invoke_background_process_state_changed(const Domain::SlicingId& id);
    int64_t get_active_processes_count() const;
    void update_status(const Domain::SlicingId id, const StatusCode status);
    void update_process(
        Domain::SlicingId id,
        Domain::Model& model,
        const Domain::ProjectMetadata& project_metadata,
        const Domain::Preset::SelectedPresetMetadata& preset_metadata,
        const Domain::ConfigPack& config,
        const Domain::BedInstance& bed,
        Domain::PostProcessPlan post_process_plan
    );
    // The post-processors of an FDM configuration for a bed, none without a resolver or for SLA.
    Domain::PostProcessPlan resolve_post_process_plan(
        const Domain::ConfigPack& config,
        const Domain::Preset::HwPrinterConfig& hw_config,
        const Domain::BedInstance& bed
    ) const;
    void create_process(
        Domain::Model& model,
        const Domain::ProjectMetadata& project_metadata,
        const Domain::Preset::SelectedPresetMetadata& preset_metadata,
        const Domain::ConfigPack& config,
        const Domain::BedInstance& bed,
        const Domain::SlicingId id,
        const Domain::PostProcessPlan& post_process_plan
    );

    // WARNING: Do not reorder, if you do not know what you are doing!
    // Any members accessed by the threads must be destroyed after
    // the threads!
    std::optional<Domain::SlicingId> m_autoslicing_id;
    mutable std::mutex m_status_mutex;
    std::map<Domain::SlicingId, StatusCode> m_statuses;

    std::deque<SlicingRequest> m_slicing_queue;
    std::map<Domain::SlicingId, UpdateRequest> m_update_requests;
    Domain::SelectionId m_current_project_id{Domain::INVALID_ID};
    Platform::IMainThreadDispatcher& m_dispatcher;
    IThumbnailImageGenerator& m_thumbnail_image_generator;
    // Runs the hook set by set_post_processing() when a process runs its plan.
    std::shared_ptr<PostProcessHookSlot> m_post_process_hook;
    std::shared_ptr<const IPostProcessPlanResolver> m_post_process_plan_resolver;
    // The plan each process was last updated with.
    std::map<Domain::SlicingId, Domain::PostProcessPlan> m_post_process_plans;
    // The physical printer name each process was last updated with.
    std::map<Domain::SlicingId, std::string> m_physical_printer_names;

    // Keep the threads last to be destroyed first.
    std::map<Domain::SlicingId, BackgroundProcess> m_processes;
};

} // namespace Slic3r::Biz::Slicing
