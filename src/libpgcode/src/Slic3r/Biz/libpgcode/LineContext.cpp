#include "Slic3r/Biz/libpgcode/LineContext.hpp"

#include <cstring>
#include <functional>

namespace Slic3r::Biz::libpgcode {

namespace {

uint32_t float_bits(const float value)
{
    uint32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

void hash_combine(size_t& seed, const size_t value)
{
    seed ^= value + size_t(0x9e3779b9) + (seed << 6) + (seed >> 2);
}

} // namespace

bool LineContext::operator==(const LineContext& other) const
{
    return layer == other.layer
        && float_bits(z) == float_bits(other.z)
        && role == other.role
        && kind == other.kind
        && object == other.object
        && tool == other.tool
        && source == other.source
        && source_plugin == other.source_plugin
        && loop == other.loop
        && perimeter_depth == other.perimeter_depth
        && perimeter_ordinal == other.perimeter_ordinal
        && island == other.island;
}

size_t LineContextHash::operator()(const LineContext& context) const
{
    size_t seed = std::hash<int32_t>{}(context.layer);
    hash_combine(seed, float_bits(context.z));
    hash_combine(seed, size_t(context.role));
    hash_combine(seed, size_t(context.kind));
    hash_combine(seed, size_t(uint32_t(context.object)));
    hash_combine(seed, size_t(uint16_t(context.tool)));
    hash_combine(seed, size_t(context.source));
    hash_combine(seed, size_t(context.source_plugin));
    hash_combine(seed, size_t(context.loop));
    hash_combine(seed, size_t(uint16_t(context.perimeter_depth)));
    hash_combine(seed, size_t(uint16_t(context.perimeter_ordinal)));
    hash_combine(seed, size_t(uint32_t(context.island)));
    return seed;
}

bool ObjectInfo::operator==(const ObjectInfo& other) const
{
    return id == other.id
        && name == other.name
        && instance == other.instance
        && bbox.defined == other.bbox.defined
        && bbox.min == other.bbox.min
        && bbox.max == other.bbox.max;
}

uint32_t LineContextTable::intern(const LineContext& context)
{
    const auto [it, inserted] = m_index.try_emplace(context, uint32_t(m_contexts.size()));
    if (inserted)
        m_contexts.emplace_back(context);
    return it->second;
}

const LineContext& unknown_line_context()
{
    static const LineContext unknown;
    return unknown;
}

} // namespace Slic3r::Biz::libpgcode
