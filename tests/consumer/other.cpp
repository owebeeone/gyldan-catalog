#include <gyldan/catalog/catalog.h>

int other() {
    return gyldan::catalog::fixed_prefix_size() == gyldan::base::ByteCount::bytes(32) ? 0 : 1;
}
