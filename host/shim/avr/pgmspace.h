// Host shim: program memory is ordinary memory.
#ifndef HOST_AVR_PGMSPACE_H_
#define HOST_AVR_PGMSPACE_H_
#include <stdint.h>
#include <string.h>
#define PROGMEM
#define PSTR(s) (s)
typedef char prog_char;
typedef int8_t prog_int8_t;
typedef uint8_t prog_uint8_t;
typedef int16_t prog_int16_t;
typedef uint16_t prog_uint16_t;
typedef int32_t prog_int32_t;
typedef uint32_t prog_uint32_t;
#define pgm_read_byte(p) (*reinterpret_cast<const uint8_t*>(p))
// Templated so pointer tables read back as pointers (32-bit on the host).
template<typename T> static inline T pgm_read_word(const T* p) { return *p; }
template<typename T> static inline T pgm_read_dword(const T* p) { return *p; }
#define memcpy_P memcpy
#define strncpy_P strncpy
#define strlen_P strlen
#endif
