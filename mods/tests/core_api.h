/* test.e-core's API: the header a provider ships for the mods that use it. */
#ifndef TGG_TEST_CORE_API_H
#define TGG_TEST_CORE_API_H

#include "tgg/mod.h"

#define TEST_CORE TGG_PROVIDER(test_e_core, "test.e-core", 1)
TGG_API(TEST_CORE, long, triple, (long x));

#endif
