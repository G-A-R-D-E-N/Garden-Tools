#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh.hpp"

#include <memory>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

struct CoversHolder {
  radicle_navmesh_covers view{};
  std::vector<radicle_navmesh_cover> covers;
  std::vector<radicle_navmesh_cover_link> links;
};

}  // namespace

extern "C" {

radicle_status radicle_navmesh_covers_decode(const radicle_env* env, const radicle_record* record,
                                             const radicle_navmesh_covers** out_covers) {
  return guarded(env, record, out_covers, "unknown exception while decoding navmesh covers",
                 [&](CoversHolder& h) -> radicle_status {
    const auto decoded = fo4::env::decode_navmesh_covers(env->value, *to_ref(record));
    if (!decoded) return fail(RADICLE_STATUS_NOT_FOUND, "record has no NVNM subrecord");
    h.covers.reserve(decoded->covers.size());
    for (const auto& c : decoded->covers) {
      radicle_navmesh_cover row{};
      for (std::size_t i = 0; i < 2; ++i) row.vertices[i] = c.vertices[i];
      for (std::size_t i = 0; i < 4; ++i) row.data[i] = c.data[i];
      h.covers.push_back(row);
    }
    h.links.reserve(decoded->cover_map.size());
    for (const auto& m : decoded->cover_map) h.links.push_back({m.key, m.cover});
    h.view.covers = data_or_null(h.covers);
    h.view.cover_count = h.covers.size();
    h.view.links = data_or_null(h.links);
    h.view.link_count = h.links.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_navmesh_covers_free(const radicle_navmesh_covers* covers) {
  clear_error();
  free_holder<CoversHolder>(covers);
}

}
