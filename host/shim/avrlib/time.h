// Host shim: milliseconds come from the host's sample counter.
#ifndef AVRLIB_TIME_H_
#define AVRLIB_TIME_H_
#include "avrlib/base.h"
namespace avrlib {
uint32_t milliseconds();
}
#endif
