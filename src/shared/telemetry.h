#ifndef TM_SHARED_TELEMETRY_H
#define TM_SHARED_TELEMETRY_H

// Compile-time gate for test-only RAM telemetry blocks and harness control
// channels. Defaults to 1 so normal builds and Dolphin test suites remain
// unchanged; pass `make TELEMETRY=0` to strip them into build/release/.
#ifndef TM_TEST_TELEMETRY
#define TM_TEST_TELEMETRY 1
#endif

#endif
