#pragma once

#include <I18n.h>

// Name on the boot and default sleep screens. A fork sets its own with
// -DCROSSPOINT_PRODUCT_NAME; names of CrossPoint services stay as they are.
inline const char* productName() {
#ifdef CROSSPOINT_PRODUCT_NAME
  return CROSSPOINT_PRODUCT_NAME;
#else
  return tr(STR_CROSSPOINT);
#endif
}
