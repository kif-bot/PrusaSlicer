#pragma once

#include <vector>
#include <list>
#include <memory>

namespace Slic3r::App {

namespace Yoga {
class Dialog;
} // namespace Yoga

class DialogNavigation
{
    struct DialogNode;
    using DialogNodePtr = std::unique_ptr<DialogNode>;

    struct DialogNode
    {
        explicit DialogNode(Yoga::Dialog* dialog, DialogNode* parent = nullptr);

        DialogNode* parent{nullptr};
        Yoga::Dialog* dialog;
        std::vector<DialogNodePtr> children;

        bool contains(DialogNode* node);
        /**
         * @return true when an open dialog of this subtree is pinned
         */
        bool keeps_open() const;
        /**
         * @brief Closes the subtree except its pinned open dialogs with their parents
         */
        void close_unpinned();
        void close();
        DialogNode* find_dialog_node(Yoga::Dialog* dialog);
    };

public:
    void insert_dialog(Yoga::Dialog* dialog, Yoga::Dialog* parent = nullptr);
    /**
     * @brief Opens the dialog with its parents and focuses it; closes the other dialogs except
     * the pinned ones with their parents; nullptr closes all dialogs
     */
    void open_dialog(Yoga::Dialog* dialog);
    /**
     * @brief Closes the dialog and its children, the other dialogs stay open
     */
    void close_dialog(Yoga::Dialog* dialog);

private:
    DialogNode* find_dialog_node(Yoga::Dialog* dialog);
    void open_tree(DialogNode* finish_node);
    std::list<DialogNode*> get_path(DialogNode* target) const;

private:
    std::vector<DialogNodePtr> m_dialogs;
};

} // namespace Slic3r::App
