#include "hotel/protocol/revision.hpp"

#include <algorithm>
#include <span>

namespace hotel {

namespace {

using revision_tables::HeaderPair;

uint16_t lookup(std::span<const HeaderPair> table, uint16_t key, uint16_t HeaderPair::*by, uint16_t HeaderPair::*gives) {
    const auto it = std::ranges::lower_bound(table, key, {}, by);
    return it != table.end() && (*it).*by == key ? (*it).*gives : 0;
}

}  // namespace

Revision revision_of(std::string_view production) { return production.starts_with("WIN63-") ? Revision::Win63 : Revision::Nitro; }

uint16_t wire_header(Revision revision, uint16_t id) {
    if (revision == Revision::Nitro) return id;
    return lookup({revision_tables::WIN63_OUT, revision_tables::WIN63_OUT_SIZE}, id, &HeaderPair::nitro, &HeaderPair::win63);
}

uint16_t packet_id(Revision revision, uint16_t header) {
    if (revision == Revision::Nitro) return header;
    return lookup({revision_tables::WIN63_IN_BY_WIRE, revision_tables::WIN63_IN_SIZE}, header, &HeaderPair::win63, &HeaderPair::nitro);
}

}  // namespace hotel
