#ifndef MESHSPLITIMPL_HPP
#define MESHSPLITIMPL_HPP

#include "Slic3r/Biz/Algorithms/TriangleMesh.hpp"
#include "Slic3r/Biz/Algorithms/Execution/ExecutionTBB.hpp"

namespace Slic3r {

template <class ExPolicy>
std::vector<Domain::Index3> create_face_neighbors_index(
    ExPolicy&& ex,
    const indexed_triangle_set& its,
    Biz::Algorithms::TriangleMesh::NeighborOrientation orientation
);

namespace meshsplit_detail {


template<class Its, class Enable = void> struct ItsWithNeighborsIndex_ {
    using Index = typename Its::Index;
    static const indexed_triangle_set &get_its(const Its &m) { return m.get_its();}
    static const Index &get_index(const Its &m) { return m.get_index(); }
};

// Define a default neighbors index for indexed_triangle_set
template<> struct ItsWithNeighborsIndex_<indexed_triangle_set> {
    using Index = std::vector<Domain::Index3>;
    static const indexed_triangle_set &get_its(const indexed_triangle_set &its) noexcept { return its; }
    static Index get_index(const indexed_triangle_set &its) noexcept
    {
        namespace execution = Slic3r::Biz::Algorithms::Execution;
        // Connected parts do not depend on the orientation of the faces.
        return create_face_neighbors_index(
            execution::ex_tbb,
            its,
            Biz::Algorithms::TriangleMesh::NeighborOrientation::Any
        );
    }
};

/// Value of a slot of a face neighbor index not computed yet.
constexpr int unknown_neighbor = -2;

/**
 * @brief Computes the slots of one face for create_face_neighbors_index(), see its_face_neighbors().
 *
 * Only the slots holding unknown_neighbor are computed. If assign_other_faces is set, the slots of the other faces
 * sharing the edges are assigned as well, which is only allowed if no other face is processed concurrently.
 */
void assign_face_neighbors(
    const indexed_triangle_set& its,
    const Biz::Algorithms::TriangleMesh::VertexFaceIndex& vertex_faces,
    size_t face_idx,
    Biz::Algorithms::TriangleMesh::NeighborOrientation orientation,
    bool assign_other_faces,
    std::vector<Domain::Index3>& neighbors
);

// Discover connected patches of facets one by one.
template<class NeighborIndex>
struct NeighborVisitor {
    NeighborVisitor(const indexed_triangle_set &its, const NeighborIndex &neighbor_index) : 
        its(its), neighbor_index(neighbor_index) {
        m_visited.assign(its.indices.size(), false);
        m_facestack.reserve(its.indices.size());
    }
    NeighborVisitor(const indexed_triangle_set &its, NeighborIndex &&aneighbor_index) : 
        its(its), neighbor_index(m_neighbor_index_data), m_neighbor_index_data(std::move(aneighbor_index)) {
        m_visited.assign(its.indices.size(), false);
        m_facestack.reserve(its.indices.size());
    }

    template<typename Visitor>
    void visit(Visitor visitor)
    {
        // find the next unvisited facet and push the index
        auto facet = std::find(m_visited.begin() + m_seed, m_visited.end(), 0);
        m_seed = facet - m_visited.begin();

        if (facet != m_visited.end()) {
            // Skip this element in the next round.
            auto idx = m_seed ++;
            if (! visitor(idx))
                return;
            this->push(idx);
            m_visited[idx] = true;
            while (! m_facestack.empty()) {
                size_t facet_idx = this->pop();
                for (auto neighbor_idx : neighbor_index[facet_idx]) {
                    assert(neighbor_idx < int(m_visited.size()));
                    if (neighbor_idx >= 0 && !m_visited[neighbor_idx]) {
                        if (! visitor(size_t(neighbor_idx)))
                            return;
                        m_visited[neighbor_idx] = true;
                        this->push(stack_el(neighbor_idx));
                    }
                }
            }
        }
    }

    const indexed_triangle_set  &its;
    const NeighborIndex         &neighbor_index;

private:
    // If initialized with &&neighbor_index, take the ownership of the data.
    const NeighborIndex          m_neighbor_index_data;

    std::vector<char>            m_visited;

    using                        stack_el = size_t;
    std::vector<stack_el>        m_facestack;
    void                         push(const stack_el &s) { m_facestack.emplace_back(s); }
    stack_el                     pop() { stack_el ret = m_facestack.back(); m_facestack.pop_back(); return ret; }

    // Last face visited.
    size_t                       m_seed { 0 };
};

} // namespace meshsplit_detail

// Funky wrapper for timinig of its_split() using various neighbor index creating methods, see sandboxes/its_neighbor_index/main.cpp
template<class IndexT> struct ItsNeighborsWrapper
{
    using Index = IndexT;
    const indexed_triangle_set &its;
    const IndexT               &index_ref;
    const IndexT                index;

    // Keeping a reference to index, the caller is responsible for keeping the index alive.
    ItsNeighborsWrapper(const indexed_triangle_set &its, const IndexT &index) : its{its}, index_ref{index} {}
    // Taking ownership of the index.
    ItsNeighborsWrapper(const indexed_triangle_set &its, IndexT &&aindex) : its{its}, index_ref{index}, index(std::move(aindex)) {}

    const auto& get_its() const noexcept { return its; }
    const auto& get_index() const noexcept { return index_ref; }
};

// Can be used as the second argument to its_split to apply a functor on each
// part, instead of collecting them into a container.
template<class Fn>
struct SplitOutputFn {

    Fn fn;

    SplitOutputFn(Fn f): fn{std::move(f)} {}

    SplitOutputFn &operator *() { return *this; }
    void           operator=(indexed_triangle_set &&its) { fn(std::move(its)); }
    void           operator=(indexed_triangle_set &its) { fn(its); }
    SplitOutputFn& operator++() { return *this; };
};

/**
 * @brief Splits a mesh into its connected components.
 * @param on_component Called once for every component as on_component(component_its, source_facet_indices), where
 *                     source_facet_indices[i] is the index of the facet of the original mesh, which the facet i of the component
 *                     is a renumbered copy of (the facets of the component have new vertex indices, so only the index identifies the original facet).
 */
template <class Its, class OnComponent>
void its_split_components(const Its& m, OnComponent on_component)
{
    using namespace meshsplit_detail;

    const indexed_triangle_set &its = ItsWithNeighborsIndex_<Its>::get_its(m);

    struct VertexConv {
        size_t part_id      = std::numeric_limits<size_t>::max();
        size_t vertex_image;
    };
    std::vector<VertexConv> vidx_conv(its.vertices.size());

    meshsplit_detail::NeighborVisitor visitor(its, meshsplit_detail::ItsWithNeighborsIndex_<Its>::get_index(m));
    
    std::vector<size_t> facets;
    for (size_t part_id = 0;; ++part_id) {
        // Collect all faces of the next patch.
        facets.clear();
        visitor.visit([&facets](size_t idx) { facets.emplace_back(idx); return true; });
        if (facets.empty())
            break;

        // Create a new mesh for the part that was just split off.
        indexed_triangle_set mesh;
        mesh.indices.reserve(facets.size());
        mesh.vertices.reserve(std::min(facets.size() * 3, its.vertices.size()));

        // Assign the facets to the new mesh.
        for (size_t face_id : facets) {
            const auto &face = its.indices[face_id];
            Domain::Index3       new_face;
            for (size_t v = 0; v < 3; ++v) {
                auto vi = face[v];

                if (vidx_conv[vi].part_id != part_id) {
                    vidx_conv[vi] = {part_id, mesh.vertices.size()};
                    mesh.vertices.emplace_back(its.vertices[size_t(vi)]);
                }

                new_face[v] = vidx_conv[vi].vertex_image;
            }

            mesh.indices.emplace_back(new_face);
        }

        on_component(std::move(mesh), facets);
    }
}

/**
 * @brief Splits a mesh into its connected components written to out_it.
 */
template <class Its, class OutputIt>
void its_split(const Its& m, OutputIt out_it)
{
    its_split_components(
        m,
        [&out_it](indexed_triangle_set&& component, const std::vector<size_t>&)
        {
            *out_it = std::move(component);
            ++out_it;
        }
    );
}

template<class Its>
std::vector<indexed_triangle_set> its_split(const Its &its)
{
    std::vector<indexed_triangle_set> ret;
    ret.reserve(3);

    its_split(its, std::back_inserter(ret));

    return ret;
}

template<class Its> 
bool its_is_splittable(const Its &m)
{
    meshsplit_detail::NeighborVisitor visitor(meshsplit_detail::ItsWithNeighborsIndex_<Its>::get_its(m), meshsplit_detail::ItsWithNeighborsIndex_<Its>::get_index(m));
    bool has_some = false;
    bool has_some2 = false;
    // Traverse the 1st patch fully.
    visitor.visit([&has_some](size_t idx) { has_some = true; return true; });
    if (has_some)
        // Just check whether there is any face of the 2nd patch.
        visitor.visit([&has_some2](size_t idx) { has_some2 = true; return false; });
    return has_some && has_some2;
}

template<class Its>
size_t its_number_of_patches(const Its &m)
{
    meshsplit_detail::NeighborVisitor visitor(meshsplit_detail::ItsWithNeighborsIndex_<Its>::get_its(m), meshsplit_detail::ItsWithNeighborsIndex_<Its>::get_index(m));
    size_t num_patches = 0;
    for (;;) {
        bool has_some = false;
        // Traverse the 1st patch fully.
        visitor.visit([&has_some](size_t idx) { has_some = true; return true; });
        if (! has_some)
            break;
        ++ num_patches;
    }
    return num_patches;
}

template <class ExPolicy>
std::vector<Domain::Index3> create_face_neighbors_index(
    ExPolicy&& ex,
    const indexed_triangle_set& its,
    const Biz::Algorithms::TriangleMesh::NeighborOrientation orientation
)
{
    if (its.indices.empty())
        return {};

    assert(! its.vertices.empty());

    const Biz::Algorithms::TriangleMesh::VertexFaceIndex vertex_faces{its};
    std::vector<Domain::Index3> neighbors(
        its.indices.size(),
        Domain::Index3{
            meshsplit_detail::unknown_neighbor,
            meshsplit_detail::unknown_neighbor,
            meshsplit_detail::unknown_neighbor
        }
    );

    namespace execution = Slic3r::Biz::Algorithms::Execution;
    // Processed sequentially, each shared edge is paired once and assigned to all the faces sharing it.
    // Processed in parallel, each face writes only its own slots.
    const bool sequential = execution::max_concurrency(ex) == 1;
    execution::for_each(
        ex,
        size_t(0),
        its.indices.size(),
        [&neighbors, &its, &vertex_faces, orientation, sequential](const size_t face_idx)
        {
            meshsplit_detail::assign_face_neighbors(
                its,
                vertex_faces,
                face_idx,
                orientation,
                sequential,
                neighbors
            );
        },
        execution::max_concurrency(ex)
    );

    return neighbors;
}

} // namespace Slic3r

#endif // MESHSPLITIMPL_HPP
