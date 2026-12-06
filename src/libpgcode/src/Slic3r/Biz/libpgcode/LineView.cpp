#include "Slic3r/Biz/libpgcode/LineView.hpp"

#include "Slic3r/Biz/libpgcode/LineContextCollector.hpp"

#include <algorithm>
#include <cassert>
#include <limits>

namespace Slic3r::Biz::libpgcode {

LineViewIterator::LineViewIterator(const LineView* parent, size_t index)
    : m_parent(parent)
    , m_index(index)
{}

std::string_view LineViewIterator::operator*() const
{
    return (*m_parent)[m_index];
}

LineViewIterator& LineViewIterator::operator++()
{
    ++m_index;
    return *this;
}

bool LineViewIterator::operator==(const LineViewIterator& other) const
{
    return m_index == other.m_index;
}

bool LineViewIterator::operator!=(const LineViewIterator& other) const
{
    return !(*this == other);
}

std::size_t LineViewIterator::line_index() const {
    return m_index;
}

LineViewIterator LineViewIterator::operator+(size_t n) const
{
    if (m_index + n > m_parent->size())
        throw std::out_of_range("Iterator out of range");
    return LineViewIterator(m_parent, m_index + n);
}

std::size_t LineViewIterator::operator-(const LineViewIterator& other) const
{
    const int result{static_cast<int>(m_index) - static_cast<int>(other.m_index)};
    if (result < 0)
        throw std::out_of_range("Iterator out of range");
    return result;
}

LineViewReverseIterator::LineViewReverseIterator(const LineView* parent, size_t index)
    : m_parent(parent)
    , m_index(index)
{}

LineViewReverseIterator& LineViewReverseIterator::operator++()
{
    --m_index;
    return *this;
}

std::string_view LineViewReverseIterator::operator*() const
{
    return (*m_parent)[m_index];
}

bool LineViewReverseIterator::operator==(const LineViewReverseIterator& other) const
{
    return m_index == other.m_index;
}

bool LineViewReverseIterator::operator!=(const LineViewReverseIterator& other) const
{
    return !(*this == other);
}

LineViewReverseIterator LineViewReverseIterator::operator+(size_t n) const
{
    if (int(m_index - n) < 0)
        throw std::out_of_range("Iterator out of range");
    return LineViewReverseIterator(m_parent, m_index - n);
}

std::size_t LineViewReverseIterator::operator-(const LineViewReverseIterator& other) const
{
    const int result{static_cast<int>(other.m_index) - static_cast<int>(m_index)};
    if (result < 0)
        throw std::out_of_range("Iterator out of range");
    return result;
}

LineViewIterator LineViewReverseIterator::base() const
{
    return LineViewIterator(m_parent, m_index + 1);
}

std::size_t LineViewReverseIterator::line_index() const {
    return m_index;
}

LineView::LineShift::LineShift(size_t line_idx)
    : orig_line_idx{ uint32_t(line_idx) }
{}

LineView::LineView(std::string&& lines)
{
    if (lines.empty() || lines.back() != '\n')
        throw std::runtime_error("LineView internal error: line has to end with '\\n'");

    m_content = std::move(lines);
    m_line_indices.emplace_back(0);
    for (uint32_t i = 1; i < m_content.size(); ++i) {
        if (m_content[i-1] == '\n')
            m_line_indices.emplace_back(i);
    }
}

bool LineView::empty() const
{
    return m_line_indices.size() == 0;
}

size_t LineView::size() const
{
    return m_line_indices.size();
}

size_t LineView::size_in_bytes() const
{
    size_t ret = m_line_indices.capacity() * sizeof(uint32_t);
    ret += m_content.capacity();
    ret += m_ctx.capacity() * sizeof(uint32_t);
    return ret;
}

const std::string& LineView::str() const {
    return m_content;
}

void LineView::check_edits(const std::vector<EditingItem>& edits) const
{
    for (size_t i = 0; i < edits.size(); ++i) {
        if (i != 0 && edits[i-1].gcode_line_id >= edits[i].gcode_line_id)
            throw std::runtime_error("LineView internal error: Edits need to be ordered and unique.");
        if (edits[i].gcode_line_id >= m_line_indices.size())
            throw std::runtime_error("LineView internal error: Trying to edit a line that does not exist.");
        if (std::any_of(edits[i].lines.begin(), edits[i].lines.end(), [](const std::string& s) { return s.empty() || s.back() != '\n'; }))
            throw std::runtime_error("LineView internal error: Lines to insert must end with a '\\n'");
    }
}

void LineView::create_ins_and_del(const std::vector<EditingItem>& edits, std::vector<LineShift>& insertions, std::vector<LineShift>& deletions) const
{
    insertions.clear();
    deletions.clear();
    for (const EditingItem& edit : edits) {
        if (edit.gcode_line_id >= m_line_indices.size())
            throw std::out_of_range("LineView does not support insertion at the end.");
        if (edit.type == EditingType::Deletion)
            deletions.emplace_back(LineShift{edit.gcode_line_id});
        else if (edit.type == EditingType::Insertion) {
            if (insertions.empty() || insertions.back().orig_line_idx != edit.gcode_line_id)
                insertions.emplace_back(LineShift{edit.gcode_line_id});
            else {                
                // Previous line was replaced by something, which created an insertion on this
                // position. Merge the lines from this one to it.
            }
            for (const std::string& s : edit.lines)
                insertions.back().lines.emplace_back(&s);
        }
        else if (edit.type == EditingType::Replacement) {
            deletions.emplace_back(LineShift{edit.gcode_line_id});
            insertions.emplace_back(LineShift{edit.gcode_line_id + 1});
            for (const std::string& s : edit.lines)
                    insertions.back().lines.emplace_back(&s);
        }
    }
}
void LineView::calculate_insertions_shifts(std::vector<LineShift>& insertions) const
{
    for (int i=int(insertions.size()) - 1; i>=0; --i) {
        // Calculate how all lines after line_idx (including) would shift
        // if this was the only insertion.
        int line_idx_shift = 0;
        int content_shift = 0;

        for (const std::string* s : insertions[i].lines) {
            ++line_idx_shift;
            content_shift += int(s->size());
        }

        // Now apply this shift to all lines which were already processed.
        for (int j=i; j<int(insertions.size()); ++j) {
            insertions[j].line_idx_shift += line_idx_shift;
            insertions[j].content_shift  += content_shift;
        }
    }
}

void LineView::apply_insertions(const std::vector<LineShift>& insertions)
{
    if (insertions.empty())
        return;
    // Iterate over the list of changes from the back and process them.
    // We will modify the content in-place.
    std::vector<uint32_t> line_indices_new;
    line_indices_new.resize(m_line_indices.size() + insertions.back().line_idx_shift);

    int first_fixed_idx = int(m_line_indices.size());
    int first_fixed_content = int(m_content.size());
    // The start of a line in the content before the insertions. A replacement of the last line
    // inserts after it, at the end of the content.
    const int content_size = int(m_content.size());
    const auto line_start  = [this, content_size](const size_t line_idx)
    { return line_idx < m_line_indices.size() ? int(m_line_indices[line_idx]) : content_size; };
    m_content.resize(m_content.size() + std::max(0, insertions.back().content_shift), '_');

    for (int edit_idx = int(insertions.size())-1; edit_idx >=0; --edit_idx) {
        const LineShift& ls = insertions[edit_idx];

        for (int i=int(first_fixed_idx)-1; i>=int(ls.orig_line_idx); --i) {
            line_indices_new[i+ls.line_idx_shift] = m_line_indices[i] + ls.content_shift;

            int content_beg = m_line_indices[i];
            int content_end = first_fixed_content;
            for (int j=content_end-1; j>=content_beg; --j)
                m_content[j+ls.content_shift] = m_content[j];
            first_fixed_content = content_beg;
        }
        first_fixed_idx = ls.orig_line_idx;

        // Now insert the new strings.
        int offset = 0;
        for (int new_line_idx = int(ls.lines.size())-1; new_line_idx >= 0; --new_line_idx) {
            const std::string& s = *ls.lines[new_line_idx];
            int content_pos =
                line_start(ls.orig_line_idx) + ls.content_shift - int(s.size()) - offset;
            std::copy(s.begin(), s.end(), m_content.begin() + content_pos);
            offset += int(s.size());
            line_indices_new[ls.orig_line_idx + ls.line_idx_shift -(ls.lines.size()-new_line_idx)] = content_pos;
        }
    }
    for (int i=int(first_fixed_idx)-1; i>=0; i--)
        line_indices_new[i] = m_line_indices[i];
    m_line_indices = line_indices_new;
}

void LineView::apply_deletions(const std::vector<LineShift>& deletions)
{
    if (deletions.empty())
        return;
    uint32_t old_line_idx = 0;
    uint32_t new_line_idx = 0;
    int new_content_idx = 0;
    int next_del_idx = 0;

    while (old_line_idx < m_line_indices.size()) {
        if (next_del_idx < int(deletions.size()) && deletions[next_del_idx].orig_line_idx <= old_line_idx) {
            ++next_del_idx;
        } else {
            m_line_indices[new_line_idx] = new_content_idx;
            for (size_t j = m_line_indices[old_line_idx]; j < (old_line_idx+1 < m_line_indices.size() ? m_line_indices[old_line_idx + 1] : m_content.size()); ++j) {
                m_content[new_content_idx] = m_content[j];
                ++new_content_idx;
            }
            ++new_line_idx;
        }
        ++old_line_idx;
    }
    m_line_indices.resize(new_line_idx);
    m_content.resize(new_content_idx);
}

void LineView::reindex_insertions(std::vector<LineShift>& insertions, const std::vector<LineShift>& deletions) const
{
    if (insertions.empty())
        return;

    // Deletions were already applied, lines referenced by insertions are now in different places. Update them.
    // This assumes that vectors are sorted in orig_line_idx. The line is shifted 
    int next_deletion_idx = 0;

    for (LineShift& insertion : insertions) {
        while (static_cast<size_t>(next_deletion_idx) < deletions.size() && deletions[next_deletion_idx].orig_line_idx < insertion.orig_line_idx)
            ++next_deletion_idx;        
        insertion.orig_line_idx -= next_deletion_idx;
    }
    // If two insertions ended up on the same line, merge them together.
    for (size_t i = 1; i < insertions.size(); ++i) {
        if (insertions[i].orig_line_idx == insertions[i-1].orig_line_idx) {
            for (const std::string* s : insertions[i].lines)
                insertions[i-1].lines.emplace_back(s);
            insertions[i].lines.clear();
        }
    }
    insertions.erase(std::remove_if(insertions.begin(), insertions.end(), [](const LineShift& ls) { return ls.lines.empty(); }), insertions.end());
}

void LineView::clear()
{
    m_content.clear(); 
    m_line_indices.clear();
    this->clear_contexts();
    m_objects.reset();
}

void LineView::reserve(size_t n)
{
    m_content.reserve(n);
}

void LineView::shrink_to_fit()
{
    m_content.shrink_to_fit();
    m_line_indices.shrink_to_fit();
    m_ctx.shrink_to_fit();
};

void LineView::apply_edits(const std::vector<EditingItem>& edits)
{
    if (edits.empty())
        return;

    std::vector<LineShift> insertions;
    std::vector<LineShift> deletions;

    check_edits(edits);
    std::shared_ptr<LineContextTable> table;
    std::vector<uint32_t> ctx = edited_context_ids(edits, table);
    create_ins_and_del(edits, insertions, deletions);
    apply_deletions(deletions);
    reindex_insertions(insertions, deletions);
    calculate_insertions_shifts(insertions);
    apply_insertions(insertions);

    if (!m_ctx.empty()) {
        if (ctx.size() != m_line_indices.size())
            throw std::runtime_error(
                "LineView internal error: Line contexts do not match the edited lines."
            );
        m_ctx = std::move(ctx);
        if (table)
            m_ctx_table = std::move(table);
    }
}

std::vector<uint32_t> LineView::edited_context_ids(
    const std::vector<EditingItem>& edits,
    std::shared_ptr<LineContextTable>& table
) const
{
    std::vector<uint32_t> ctx;
    if (m_ctx.empty())
        return ctx;

    size_t added = 0;
    for (const EditingItem& edit : edits)
        added += edit.lines.size();
    ctx.reserve(m_ctx.size() + added);

    // The move kind of a new line is derived from its text if it is not a move. The kind of a new
    // move depends on the state of the preceding lines, it keeps the inherited kind.
    std::vector<uint32_t> other_kind_ids;
    auto new_line_context_id = [&](const uint32_t id, const std::string& line) -> uint32_t
    {
        const LineContextTable& contexts = table ? *table : *m_ctx_table;
        if (contexts[id].kind == MoveKind::Other || is_move_command(line))
            return id;
        if (!table)
            table = std::make_shared<LineContextTable>(*m_ctx_table);
        if (other_kind_ids.size() <= id)
            other_kind_ids.resize(size_t(id) + 1, std::numeric_limits<uint32_t>::max());
        if (other_kind_ids[id] == std::numeric_limits<uint32_t>::max()) {
            LineContext context = (*table)[id];
            context.kind        = MoveKind::Other;
            other_kind_ids[id]  = table->intern(context);
        }
        return other_kind_ids[id];
    };

    // Edits are ordered and unique (check_edits()). Each string of EditingItem::lines is one line.
    auto edit_it = edits.begin();
    for (size_t line_idx = 0; line_idx < m_ctx.size(); ++line_idx) {
        const uint32_t id = m_ctx[line_idx];
        if (edit_it == edits.end() || edit_it->gcode_line_id != line_idx) {
            ctx.emplace_back(id);
            continue;
        }
        switch (edit_it->type) {
        case EditingType::Insertion:
            // The new lines precede the line they are inserted at.
            for (const std::string& line : edit_it->lines)
                ctx.emplace_back(new_line_context_id(id, line));
            ctx.emplace_back(id);
            break;
        case EditingType::Replacement:
            for (const std::string& line : edit_it->lines)
                ctx.emplace_back(new_line_context_id(id, line));
            break;
        case EditingType::Deletion:
            break;
        }
        ++edit_it;
    }
    return ctx;
}

LineView LineView::slice(size_t first, size_t last) const
{
    if (first > last || last > m_line_indices.size())
        throw std::out_of_range("LineView: Slice out of range");

    LineView out;
    out.m_objects = m_objects;
    if (first == last)
        return out;

    const uint32_t content_begin = m_line_indices[first];
    const size_t content_end =
        last < m_line_indices.size() ? m_line_indices[last] : m_content.size();
    out.m_content.assign(m_content, content_begin, content_end - content_begin);
    out.m_line_indices.reserve(last - first);
    for (size_t i = first; i < last; ++i)
        out.m_line_indices.emplace_back(m_line_indices[i] - content_begin);
    if (!m_ctx.empty()) {
        out.m_ctx.assign(m_ctx.begin() + first, m_ctx.begin() + last);
        out.m_ctx_table = m_ctx_table;
    }
    return out;
}

void LineView::append(const LineView& other)
{
    const size_t old_size = m_line_indices.size();
    // Indices of the objects of `other` in the merged object table, empty if they are the same.
    std::vector<int32_t> object_remap;
    if (other.m_objects && !other.m_objects->empty() && other.m_objects != m_objects) {
        if (old_size == 0 || !m_objects || m_objects->empty()) {
            m_objects = other.m_objects;
        } else if (*m_objects != *other.m_objects) {
            auto objects = std::make_shared<ObjectTable>(*m_objects);
            object_remap.reserve(other.m_objects->size());
            for (const ObjectInfo& object : *other.m_objects) {
                auto it = std::find(objects->begin(), objects->end(), object);
                if (it == objects->end())
                    it = objects->insert(objects->end(), object);
                object_remap.emplace_back(int32_t(it - objects->begin()));
            }
            m_objects = std::move(objects);
        }
    }
    if (other.empty())
        return;

    if (this->has_contexts() || other.has_contexts()) {
        if (old_size == 0) {
            m_ctx       = other.m_ctx;
            m_ctx_table = other.m_ctx_table;
        } else if (m_ctx_table && m_ctx_table == other.m_ctx_table && object_remap.empty()) {
            m_ctx.insert(m_ctx.end(), other.m_ctx.begin(), other.m_ctx.end());
        } else {
            // Merge the context tables, the lines of a view without contexts get the unknown context.
            auto table = m_ctx_table ?
                std::make_shared<LineContextTable>(*m_ctx_table) :
                std::make_shared<LineContextTable>();
            if (m_ctx.empty())
                m_ctx.assign(old_size, table->intern(unknown_line_context()));
            if (other.m_ctx.empty()) {
                m_ctx.insert(m_ctx.end(), other.size(), table->intern(unknown_line_context()));
            } else {
                std::vector<uint32_t> remap(other.m_ctx_table->size());
                for (uint32_t i = 0; i < remap.size(); ++i) {
                    LineContext context = (*other.m_ctx_table)[i];
                    if (!object_remap.empty() && context.object >= 0)
                        context.object = size_t(context.object) < object_remap.size() ?
                            object_remap[size_t(context.object)] :
                            -1;
                    remap[i] = table->intern(context);
                }
                for (const uint32_t id : other.m_ctx)
                    m_ctx.emplace_back(remap[id]);
            }
            m_ctx_table = std::move(table);
        }
    }

    const uint32_t content_offset = uint32_t(m_content.size());
    m_content += other.m_content;
    m_line_indices.reserve(old_size + other.m_line_indices.size());
    for (const uint32_t idx : other.m_line_indices)
        m_line_indices.emplace_back(idx + content_offset);
}

bool LineView::has_contexts() const
{
    return !m_ctx.empty();
}

const LineContext& LineView::context(size_t index) const
{
    if (index >= m_line_indices.size())
        throw std::out_of_range("LineView: Index out of range");
    return m_ctx.empty() ? unknown_line_context() : (*m_ctx_table)[m_ctx[index]];
}

uint32_t LineView::context_id(size_t index) const
{
    if (index >= m_ctx.size())
        throw std::out_of_range("LineView: Context index out of range");
    return m_ctx[index];
}

const std::vector<uint32_t>& LineView::context_ids() const
{
    return m_ctx;
}

const std::shared_ptr<const LineContextTable>& LineView::context_table() const
{
    return m_ctx_table;
}

void
LineView::set_contexts(std::shared_ptr<const LineContextTable> table, std::vector<uint32_t>&& ids)
{
    if (ids.size() != m_line_indices.size())
        throw std::runtime_error(
            "LineView internal error: The number of line contexts does not match the number of lines."
        );
    if (!ids.empty()) {
        if (!table)
            throw std::runtime_error(
                "LineView internal error: Line contexts without a context table."
            );
        if (std::any_of(
                ids.begin(),
                ids.end(),
                [&table](uint32_t id) { return id >= table->size(); }
            ))
            throw std::runtime_error("LineView internal error: Line context out of range.");
    }
    m_ctx       = std::move(ids);
    m_ctx_table = m_ctx.empty() ? nullptr : std::move(table);
}

void LineView::clear_contexts()
{
    m_ctx.clear();
    m_ctx_table.reset();
}

const ObjectTable& LineView::objects() const
{
    static const ObjectTable empty;
    return m_objects ? *m_objects : empty;
}

void LineView::set_objects(ObjectTable objects)
{
    m_objects = std::make_shared<const ObjectTable>(std::move(objects));
}

LineViewIterator LineView::begin() const { return const_iterator(this, 0); }
LineViewIterator LineView::end() const { return const_iterator(this, m_line_indices.size()); }
LineViewReverseIterator LineView::rbegin() const { return const_reverse_iterator(this, size() - 1); }
LineViewReverseIterator LineView::rend() const { return const_reverse_iterator(this, size_t(-1)); }

std::string_view LineView::operator[](size_t index) const
{
    if (index >= m_line_indices.size()) {
        throw std::out_of_range("LineView: Index out of range");
    }
    size_t start = m_line_indices[index];
    size_t end = (index + 1 < m_line_indices.size()) ? m_line_indices[index + 1]  : m_content.size();
    return std::string_view(m_content.data() + start, end - start);
}

void LineView::push_lines(const std::string& lines)
{
    if (lines.empty() || lines.back() != '\n')
        throw std::runtime_error("LineView internal error: line has to end with '\\n'");

    auto newline_it{std::find(lines.begin(), lines.end(), '\n')};
    m_line_indices.push_back(m_content.size());
    while (std::next(newline_it) != lines.end()) {
        m_line_indices.push_back(m_content.size() + std::distance(lines.begin(), newline_it) + 1);
        newline_it = std::find(std::next(newline_it), lines.end(), '\n');
    }

    m_content.insert(m_content.end(), lines.begin(), lines.end());

    // Lines pushed into a view with contexts inherit the context of the previous last line.
    if (!m_ctx.empty())
        m_ctx.resize(m_line_indices.size(), m_ctx.back());
}

size_t LineView::line_length(size_t i) const
{
    return (i+1 < m_line_indices.size() ? m_line_indices[i+1] : m_content.size()) - m_line_indices[i];
}

} // namespace Slic3r::Biz::libpgcode
