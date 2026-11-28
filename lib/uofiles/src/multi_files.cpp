#include "uofiles/multi.h"

namespace uofiles
{

void MultiFiles::close() noexcept
{
    m_mul.close();
    m_collection.close();
}

MultiSource MultiFiles::source_of(std::uint32_t id) const noexcept
{
    const bool in_mul = m_mul.is_open() && m_mul.has(id);
    const bool in_collection = m_collection.is_open() && m_collection.has(id);
    if (m_priority == MultiPriority::mul_first)
        return in_mul ? MultiSource::mul : (in_collection ? MultiSource::multi_collection : MultiSource::none);
    return in_collection ? MultiSource::multi_collection : (in_mul ? MultiSource::mul : MultiSource::none);
}

ReadStatus MultiFiles::read(std::uint32_t id, std::vector<MultiComponent>& out, Error& err, ReadScratch* scratch,
                            MultiSource* source) const
{
    const MultiSource from = source_of(id);
    if (source != nullptr)
        *source = from;
    switch (from)
    {
        case MultiSource::mul:
            return m_mul.read(id, out, err, scratch);
        case MultiSource::multi_collection:
            return m_collection.read(id, out, err, scratch);
        case MultiSource::none:
            break;
    }
    out.clear();
    return ReadStatus::missing;
}

} // namespace uofiles
