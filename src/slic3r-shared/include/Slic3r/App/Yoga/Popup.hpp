#pragma once

#include "Slic3r/App/Yoga/Window.hpp"

#include <optional>

namespace Slic3r::App::Yoga {

class RootItem;
class Popup;
using WindowPtr = std::unique_ptr<Window>;
using PopupPtr  = std::unique_ptr<Popup>;

/**
 * @warning This class contains a content_item() where all
 * children are parented
 */
class Popup : public Object
{
public:
    struct Callbacks
    {
        std::function<void()> opened{nullptr};
        std::function<void()> closed{nullptr};
    };

    Popup();
    ~Popup() override;

    Callbacks& callbacks();

    /**
     * @return true when the user moved/resized the popup and it no longer follows the attachment
     */
    bool detached() const;

    /**
     * @param item that the Popup is attached to
     */
    void attach_to_item(
        Item* item,
        Position preferred_position = Position::Right,
        const Unit& offset          = 10,
        AlignU preferred_aligment   = AlignU::Center
    );
    /**
     * @param item - any item from the tree, from which Popup will source RootItem
     */
    void attach_to_center();

    bool opened() const;
    void open();
    void open_at(const Vec2f& pos);
    void close();

    Window* content_item() const;

    void render(const Vec2f& pos, const Vec2f& size) override;
    void resize(const SizeInfo& size_info) override;

    void check_resized();

    const Unit& offset() const;
    void set_offset(const Unit& offset);

    Position preferred_position() const;
    void set_preferred_position(Position preferred_position);

    AlignU preferred_aligment() const;
    void set_preferred_aligment(AlignU preferred_aligment);

    bool allow_fallback_position() const;
    void set_allow_fallback_position(bool allow_fallback_position);

protected:
    void set_content_item(WindowPtr content_item);
    /**
     * @brief Breaks the attachment until the popup is closed, keeping the current geometry
     * @note Call it whenever the user or the code moved a detached popup
     */
    void detach();
    /**
     * @brief Detaches at pos, e.g. a remembered position; unlike a move, a position outside the
     * current viewport is kept for when the viewport grows
     */
    void detach_at(const Vec2f& pos);
    /**
     * @brief Follows the attachment again (undoes detach()); a free-standing popup returns to
     * the position it was opened at
     */
    void reattach();
    /**
     * @return position the popup was placed at: for a detached popup the last position it was
     * moved to inside the viewport of that time, even while a smaller viewport shifts it
     */
    Vec2f placed_position() const;

    void root_item_about_to_update() override;

private:
    virtual void on_about_to_show();
    virtual void on_about_to_close();
    /**
     * @brief Called right before the popup is shown, before on_about_to_show
     */
    virtual void load_geometry();
    /**
     * @brief Called once the popup is closed
     */
    virtual void reset_geometry();

    // ------------ intentionally hidden ---------------
    void prepend(ObjectPtr child) override;
    void append(ObjectPtr child) override;
    void insert(ObjectPtr child, size_t index) override;
    ObjectPtr remove(Object* child) override;
    // ------------ intentionally hidden ---------------

private:
    Callbacks m_callbacks;

    YGNodeRef m_popup_node = nullptr;
    Window* m_content_item = nullptr;

    enum class AttachedType
    {
        Item, ///< Attaches popup to an Item, uses Preferred position and offset
        Center, ///< Attaches popup to the center of the screen
        FreeStanding ///< popup can be moved anywhere within the screen
    };

    AttachedType m_attached_type = AttachedType::FreeStanding;
    bool m_detached              = false;
    /// Position a detached popup was last moved to, inside the viewport of that time; a smaller
    /// viewport only shifts the displayed position, so the popup returns here when it grows again
    /// (std::nullopt: moved since the last layout, take the content item position)
    std::optional<Vec2f> m_placed_pos;
    /// Position passed to open_at()
    std::optional<Vec2f> m_open_pos;
    ////////////////////AttachedType::Item/////////////////////
    Item* m_attached_to            = nullptr;
    Position m_preferred_position  = Position::Right;
    AlignU m_preferred_aligment    = AlignU::Center;
    bool m_allow_fallback_position = false;
    EvaluatedUnit m_offset;
    ///////////////////////////////////////////////////////////
    Vec2f m_last_size;
    Vec2f m_last_attached_pos;
    SizeInfo m_last_size_info;

    // hack
    bool m_resized = false;
    bool m_opened  = false;
};

} // namespace Slic3r::App::Yoga
