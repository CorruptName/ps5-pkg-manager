#pragma once

namespace kfc::store_broker::resident {
// The combined ELF includes the V2 adapter and renderer. Advertise that support
// independently of queue routing, which still uses PKG Manager's install API.
inline constexpr unsigned pkgmgr_layout_version = 2;
}
