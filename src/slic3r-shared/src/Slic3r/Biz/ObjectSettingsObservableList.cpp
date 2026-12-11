#include "Slic3r/Biz/ObjectSettingsObservableList.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace Slic3r::Biz {

// With the wipe tower, the extrusions of an object with "Wipe into this object" are printed by
// the tools that need purging (ToolOrdering, is_overriddable(), mark_wiping_extrusions()), so
// these settings do not decide which tool prints such an object. Without the wipe tower, an
// extrusion is printed by its own extruder when that tool is on the layer.
static bool is_extruder_assignment(const std::string& name)
{
    static constexpr std::array<std::string_view, 4>
        keys{"extruder", "perimeter_extruder", "infill_extruder", "solid_infill_extruder"};
    return std::ranges::find(keys, name) != keys.end();
}

static bool has_wipe_into_objects(const Domain::ConfigBox& object_settings)
{
    const Domain::ConfigItem* item{object_settings.items.find("wipe_into_objects")};
    return item && item->get<bool>();
}

ObjectSettingsObservableList::ObjectSettingsObservableList(
    Scene::SceneInteractor& scene_interactor
) :
    m_scene_interactor{scene_interactor}
{}

const OverrideItem& ObjectSettingsObservableList::at(size_t index) const
{
    ASSERT(index < m_items.size());

    return *m_items.at(index).get();
}

size_t ObjectSettingsObservableList::size() const
{
    return m_items.size();
}

void ObjectSettingsObservableList::set_object_settings_source(
    const Domain::ConfigBox* object_settings_source
)
{
    m_object_settings_source = object_settings_source;
}

void ObjectSettingsObservableList::set_wipe_into_objects_purges(bool purges)
{
    if (m_wipe_into_objects_purges == purges) {
        return;
    }
    m_wipe_into_objects_purges = purges;
    notify_updated(update_unused_by_wipe_into_objects());
}

void ObjectSettingsObservableList::
    set_sources(const std::vector<Domain::ConfigBox*>& sources, bool wipe_into_objects_purges)
{
    std::vector<OverrideItemPtr> new_items;
    std::unordered_map<OverrideItem*, std::set<Domain::ConfigBox*>> new_item_sources;
    ItemMap new_item_index;

    auto find_item_new = [&](const std::string& name) -> OverrideItem*
    {
        ItemMap::const_iterator it = new_item_index.find(name);

        return it == new_item_index.end() ? nullptr : new_items.at(it->second).get();
    };

    // 1. Go through all Config Boxes and populate m_item_sources, m_items and m_item_index
    for (Domain::ConfigBox* box : sources) {
        for (const Domain::ConfigItem& config_item : box->items.all_items()) {
            OverrideItem* item = find_item_new(config_item.name());
            if (!item) {
                OverrideItemPtr& item_ptr = new_items.emplace_back(
                    std::make_unique<OverrideItem>(
                        config_item.name(),
                        false,
                        std::optional<bool>(),
                        &config_item
                    )
                );
                new_item_sources[item_ptr.get()].insert(box);
                new_item_index.insert({config_item.name(), new_items.size() - 1});
            } else {
                new_item_sources[item].insert(box);
            }
        }

        for (const Domain::ConfigItem& config_item : box->overrides.all_items()) {
            OverrideItem* item = find_item_new(config_item.name());
            if (!item) {
                OverrideItemPtr& item_ptr = new_items.emplace_back(
                    std::make_unique<OverrideItem>(
                        config_item.name(),
                        false,
                        box->overrides.get(config_item.name()).has_value(),
                        &config_item
                    )
                );
                new_item_sources[item_ptr.get()].insert(box);
                new_item_index.insert({config_item.name(), new_items.size() - 1});
            } else {
                new_item_sources[item].insert(box);
                item->overriden =
                    item->overriden.value() || box->overrides.get(item->name).has_value();
            }
        }
    }

    invoke_listeners<IListObserver<OverrideItem>>([&](IListObserver<OverrideItem>* l)
                                                  { l->on_will_be_reset(); });

    m_sources                  = sources;
    m_wipe_into_objects_purges = wipe_into_objects_purges;

    m_items        = std::move(new_items);
    m_item_index   = std::move(new_item_index);
    m_item_sources = std::move(new_item_sources);

    // 2. Go through all items and cache if the item values are mixed
    for (OverrideItemPtr& item : m_items) {
        update_overriden(item.get());
    }
    update_unused_by_wipe_into_objects();

    invoke_listeners<IListObserver<OverrideItem>>([&](IListObserver<OverrideItem>* l)
                                                  { l->on_reset(); });
}

void
ObjectSettingsObservableList::set_value(const std::string& key, const Domain::ConfigValue& value)
{
    OverrideItem* item = find_item(key);

    ASSERT(item, "key has to correspond to existing item");

    if (item->is_override()) {
        for (Domain::ConfigBox* box : m_item_sources.at(item)) {
            box->overrides.set(key, value);
        }
        item->overriden = true;
    } else {
        for (Domain::ConfigBox* box : m_item_sources.at(item)) {
            box->items.opt(key).set(value);
        }
    }

    update_overriden(item);

    std::vector<size_t> updated{update_unused_by_wipe_into_objects()};
    if (std::ranges::find(updated, m_item_index.at(key)) == updated.end()) {
        updated.push_back(m_item_index.at(key));
    }

    m_scene_interactor.undo_provider().take_snapshot(UndoSnapshotType::SetPartSettingsValue);

    notify_updated(updated);
}

void ObjectSettingsObservableList::set_override(const std::string& key, bool enabled)
{
    OverrideItem* item = find_item(key);

    ASSERT(item && item->is_override(), "key has to correspond with existing override item");

    item->overriden = enabled;

    for (Domain::ConfigBox* box : m_item_sources.at(item)) {
        enabled ? box->overrides.enable(key) : box->overrides.disable(key);
    }

    invoke_listeners<IListObserver<OverrideItem>>([&](IListObserver<OverrideItem>* l)
                                                  { l->on_updated({m_item_index.at(key)}); });
}

const Domain::ConfigValue*
ObjectSettingsObservableList::find_object_value(const std::string& key, size_t index)
{
    if (m_object_settings_source) {
        return &m_object_settings_source->find(key).item->value();
    }
    return nullptr;
}

OverrideItem* ObjectSettingsObservableList::find_item(const std::string& name)
{
    ItemMap::const_iterator it = m_item_index.find(name);

    return it == m_item_index.end() ? nullptr : m_items.at(it->second).get();
}

void ObjectSettingsObservableList::update_overriden(OverrideItem* item)
{
    const Domain::ConfigValue value = item->config_item->value();

    item->mixed = false;
    if (item->overriden.has_value()) { // override
        bool overriden = item->overriden.value();
        for (Domain::ConfigBox* source : m_item_sources.at(item)) {
            std::optional<Domain::ConfigItem> source_val = source->overrides.get(item->name);
            if (overriden != source_val.has_value()
                || value != source->overrides.find(item->name)->value())
            {
                item->mixed = true;
                break;
            }
        }
    } else { // item
        for (Domain::ConfigBox* source : m_item_sources.at(item)) {
            if (value != source->items.find(item->name)->value()) {
                item->mixed = true;
                break;
            }
        }
    }
}

bool ObjectSettingsObservableList::wipe_into_objects() const
{
    if (!m_wipe_into_objects_purges) {
        return false;
    }
    if (m_object_settings_source) {
        // Volume selection: the parts of one object.
        return has_wipe_into_objects(*m_object_settings_source);
    }
    // Instance selection: the settings are unused only if they are unused for every object.
    return !m_sources.empty()
        && std::ranges::all_of(
            m_sources,
            [](const Domain::ConfigBox* source) { return has_wipe_into_objects(*source); }
        );
}

std::vector<size_t> ObjectSettingsObservableList::update_unused_by_wipe_into_objects()
{
    const bool wipe_into_objects{this->wipe_into_objects()};

    std::vector<size_t> updated;
    for (size_t index = 0; index < m_items.size(); ++index) {
        OverrideItem& item{*m_items[index]};
        const bool unused{wipe_into_objects && is_extruder_assignment(item.name)};
        if (item.unused_by_wipe_into_objects != unused) {
            item.unused_by_wipe_into_objects = unused;
            updated.push_back(index);
        }
    }
    return updated;
}

void ObjectSettingsObservableList::notify_updated(const std::vector<size_t>& indices)
{
    for (const size_t index : indices) {
        invoke_listeners<IListObserver<OverrideItem>>(
            [&](IListObserver<OverrideItem>* l) { l->on_updated({index}); }
        );
    }
}

} // namespace Slic3r::Biz
