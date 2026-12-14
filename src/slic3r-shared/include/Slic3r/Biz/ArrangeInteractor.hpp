#pragma once

#include "Slic3r/Biz/Arrange/Arrange.hpp"
#include "Slic3r/Biz/Arrange/Settings.hpp"
#include "Slic3r/Biz/IArrangeEventsListener.hpp"
#include "Slic3r/Biz/IUndoProvider.hpp"
#include "Slic3r/Biz/Scene/SceneInteractor.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <vector>

namespace Slic3r {
struct SequentialArrangeResult;
} // namespace Slic3r

namespace Slic3r::Biz {

struct Pack
{
    Arrange::InstanceTransforms trafos;
    Domain::BoundingBox2d bounding_box;
};

struct BedToArrange {
    Domain::BedRef ref;
    std::size_t index{};
    Domain::ConstModelInstanceList arrangeable;
    Domain::ConstModelInstanceList fixed;
    bool fixed_wipe_tower{false};
};

using Packs = std::vector<Pack>;

/**
 * @brief The result of a successful ArrangeInteractor::check_sequential_arrange(): the solver's
 *        placements and print order, which passed the refusals of arrange_beds(). It is applied
 *        by ArrangeInteractor::apply_checked_sequential_arrange() without solving again.
 */
struct CheckedSequentialArrange
{
    Domain::SelectionId project_id{Domain::INVALID_ID};
    std::size_t config_container_id{};
    std::vector<Domain::BedRef> target_beds;
    bool all_beds{false};
    bool kept_other_printers{false};
    // Empty for a printer that is not sequential: there is nothing to apply.
    std::shared_ptr<const SequentialArrangeResult> result;
};

/**
 * @brief What ArrangeInteractor::apply_checked_sequential_arrange_outcome() did with a checked
 *        result.
 */
enum class CheckedSequentialArrangeOutcome
{
    // The result was applied: the scene changed.
    Applied,
    // The result is valid and places nothing (no printable instance): nothing changed.
    NothingToPlace,
    // The result was refused, reported by IArrangeEventsListener::on_sequential_arrange_failed()
    // or not: nothing changed.
    Refused
};

class ArrangeInteractor : public WithListeners<IArrangeEventsListener>
{
public:
    ArrangeInteractor(Scene::SceneInteractor& scene_interactor, const Domain::Workbench& workbench);

    void arrange(
        const Domain::SelectionId project_id,
        const std::vector<BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra,
        const Arrange::Settings& settings,
        std::function<void()> on_finished,
        const std::string& job_name = "arrange"
    );

    /**
     * @brief Arranges whole beds: all instances of a printer ("arrange all") when
     *        @p config_container_to_add_beds is set, otherwise the arrangeable instances of each of
     *        @p beds ("arrange selected beds").
     *
     * For an FFF printer with complete_objects (see is_sequential()), this is a sequential
     * arrange: the instances get positions, beds and a print order (the order of the objects in
     * the model) in which the extruder does not hit an already printed object. The instances of
     * one object stay together. Instances that do not fit go to new beds. Unprintable instances
     * on the arranged beds move to new beds. Instances on the beds of other printers are not
     * moved, and the arrange is refused when it would change the order of the objects on a bed of
     * another sequential printer. When the selected beds are arranged, every instance of an
     * arranged object on this printer must be on these beds, and the result must not split an
     * object between beds when the printer has other beds. From @p settings, the rotations, the
     * spacing and the spacing from the bed apply. The result applies only while @p project_id is
     * the selected project. Failures are reported by
     * IArrangeEventsListener::on_sequential_arrange_failed() and change nothing.
     *
     * Otherwise this is arrange().
     *
     * @param on_finished Called in every case, with whether anything was changed. The ordinary
     *        arrange always reports a change.
     */
    void arrange_beds(
        Domain::SelectionId project_id,
        const std::vector<BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra,
        const Arrange::Settings& settings,
        std::function<void(bool applied)> on_finished,
        const std::string& job_name = "arrange"
    );

    /**
     * @brief Runs the sequential arrange of arrange_beds() without changing anything: the solver
     *        and the refusals of arrange_beds() run, and failures are reported the same way, by
     *        IArrangeEventsListener::on_sequential_arrange_failed(). For a printer that is not
     *        sequential (see is_sequential()), nothing runs, as the ordinary arrange cannot fail.
     *
     * arrange_beds() is this check followed by apply_checked_sequential_arrange().
     *
     * @param on_finished Called in every case, with the checked result, or std::nullopt when the
     *        arrange fails, is canceled, or its project is no longer selected. For a printer that
     *        is not sequential, the result has nothing to apply.
     */
    void check_sequential_arrange(
        Domain::SelectionId project_id,
        const std::vector<BedToArrange>& beds,
        std::optional<std::size_t> config_container_to_add_beds,
        const Domain::ConstModelInstanceList& extra,
        const Arrange::Settings& settings,
        std::function<void(const std::optional<CheckedSequentialArrange>& checked)> on_finished,
        const std::string& job_name = "arrange"
    );

    /**
     * @brief Applies a result of check_sequential_arrange() at once, without solving again: the
     *        positions, the beds and the print order, as arrange_beds() does. The refusals of
     *        arrange_beds() run again on the same result, so a scene changed since the check can
     *        still refuse it, reported as by arrange_beds().
     *
     * @return Whether anything was changed. False when @p checked has nothing to apply, or its
     *         project is no longer the selected one.
     */
    bool apply_checked_sequential_arrange(const CheckedSequentialArrange& checked);

    /**
     * @brief apply_checked_sequential_arrange(), telling a refusal apart from a valid result with
     *        nothing to place. Both change nothing, but only the refusal means that the result could
     *        not be applied: @p checked has no solver result, its project is gone or no longer the
     *        selected one, its printer is gone, or the refusals of arrange_beds() hold.
     */
    CheckedSequentialArrangeOutcome
    apply_checked_sequential_arrange_outcome(const CheckedSequentialArrange& checked);

    /**
     * @brief Whether arrange_beds() arranges the beds of the config container for sequential
     *        printing: the printer is FFF and complete_objects is on.
     */
    bool is_sequential(Domain::SelectionId project_id, std::size_t config_container_id) const;

    /**
     * @brief Auto-arranges freshly added instances on the target bed, keeping every other
     *        instance fixed, and takes a single undo snapshot once the operation finished.
     *
     * @param project_id ID of the target project.
     * @param added_instances Instance-level element refs of the newly added items to arrange.
     * @param target_bed Bed to arrange the new instances on.
     * @param snapshot_type Undo the snapshot type.
     */
    void arrange_added_instances(
        Domain::SelectionId project_id,
        const Domain::ElementRefs& added_instances,
        const Domain::BedRef& target_bed,
        UndoSnapshotType snapshot_type
    );

    /**
     * @brief Calls @p fn once no arrange_added_instances() operation is pending, immediately if none is.
     */
    void run_when_added_arranged(std::function<void()> fn);

private:
    Scene::SceneInteractor& m_scene_interactor;
    const Domain::Workbench& m_workbench;

    struct PendingArrange
    {
        Domain::SelectionId project_id{Domain::INVALID_ID};
        std::set<size_t> instance_ids;
        Domain::BedRef target_bed;
        UndoSnapshotType snapshot_type{};
    };

    std::queue<PendingArrange> m_added_arrange_queue;
    std::vector<std::function<void()>> m_added_arranged_waiters;

    void process_added_arrange_queue();
    void notify_added_arranged();

    void arrange_sequential(
        Domain::SelectionId project_id,
        std::size_t config_container_id,
        const std::vector<BedToArrange>& beds,
        bool all_beds,
        const Domain::ConstModelInstanceList& instances,
        const Arrange::Settings& settings,
        std::function<void(const std::optional<CheckedSequentialArrange>& checked)> on_solved,
        const std::string& job_name
    );

    // With @p apply, whether the result was applied: it can still be refused. Without it, nothing
    // changes, and the result is whether it would be applied or has nothing to place.
    bool apply_sequential_arrange_result(
        Domain::SelectionId project_id,
        std::size_t config_container_id,
        const std::vector<Domain::BedRef>& target_beds,
        bool all_beds,
        const SequentialArrangeResult& result,
        bool apply
    );

    void
    notify_sequential_arrange_failed(Domain::SelectionId project_id, SequentialArrangeError error);

    // SequentialArrangeError::ObjectOutOfRange, naming the object of @p instance_id when the
    // project has it.
    void notify_sequential_arrange_out_of_range(
        Domain::SelectionId project_id,
        std::optional<std::size_t> instance_id
    );

    void apply_local_arrange_result(
        const Domain::SelectionId project_id,
        const std::vector<std::pair<Domain::BedRef, Pack>>& packs,
        const Packs& unpacked_packs,
        std::optional<std::size_t> config_container_to_add_beds);
};
} // namespace Slic3r::Biz
