// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
#include <cstdint>

namespace aurora::fzr::geom {
// (worm-1) THE STICKY SLOTS: a table of 8 matrix slots loaded over what the slots hold (`held`, updated): an entry 0xFF loads
// nothing and leaves the slot as it was (fn_80078BC4 / fn_80078C28: u_gxutil_upload_some_mtx only for an entry other than 0xFF).
// The walk applies, per stitched model, the model's table (fn_80078C28, before its meshes) and then, mesh by mesh in the model's
// order, the mesh's table (fn_800789D8's fn_80078BC4 at its start) and its stitched pair's (before the pair's lists): the
// entries fn_80077E7C / fn_80077F8C / fn_800780A4 draw them in (every mesh, or the opaque ones, from the first). (Not met on the
// disc: a stitched model with translucent meshes drawn alone by fn_800781B8 would start them from the model's table; every
// stitched model of the disc has none.)
inline void sticky_bones(uint8_t held[8], const uint8_t table[8]) noexcept {
  for (int i = 0; i < 8; ++i)
    if (table[i] != 0xFF)
      held[i] = table[i];
}
}  // namespace aurora::fzr::geom
