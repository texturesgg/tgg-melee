#ifndef RUNTIME_PLATFORM_H
#define RUNTIME_PLATFORM_H

#include <stdbool.h> // IWYU pragma: export
#include <stddef.h>  // IWYU pragma: export

#include <dolphin/types.h> // IWYU pragma: export
#include <sys/types.h>     // IWYU pragma: export

/// @typedef bool
/// @note Dolphin's #BOOL macro is not supported.
/// @typedef BOOL
/// @deprecated Use #bool instead.
#undef BOOL

/// @def false
/// @note Dolphin's #FALSE macro is not supported.
/// @def FALSE
/// @deprecated Use #false instead.
#undef FALSE

/// @def true
/// @note Dolphin's #TRUE macro is not supported.
/// @def TRUE
/// @deprecated Use #true instead.
#undef TRUE

/// The underlying type of an @c enum, used as a placeholder
typedef int enum_t;

/// A @c void callback with no arguments.
typedef void (*Event)(void);

typedef bool (*Predicate)(void);

#if defined(__MWERKS__) && defined(__PPCGEKKO__)
#define MWERKS_GEKKO
#endif

#if defined(__MWERKS__) && !defined(M2CTX)
#define ASM asm
#else
#define ASM
#endif

#ifndef UNUSED
#if defined(__clang__) || defined(__GNUC__)
#define UNUSED __attribute__((unused))
#define ATTRIBUTE_NORETURN __attribute__((noreturn))
#define ATTRIBUTE_NONSTRING __attribute__((nonstring))
#else
#define UNUSED
#define ATTRIBUTE_NORETURN
#define ATTRIBUTE_NONSTRING
#endif
#endif

#ifndef ATTRIBUTE_ALIGN
#if defined(__MWERKS__) || defined(__GNUC__)
#define ATTRIBUTE_ALIGN(num) __attribute__((aligned(num)))
#elif defined(_MSC_VER)
#define ATTRIBUTE_ALIGN(num)
#else
#error unknown compiler
#endif
#endif

#ifndef AT_ADDRESS
#ifdef PERMUTER
#define AT_ADDRESS(x) = FIXEDADDR(x)
#elif defined(__MWERKS__) && !defined(M2CTX)
#define AT_ADDRESS(x) : (x)
#else
#define AT_ADDRESS(x)
#endif
#endif

#ifdef MWERKS_GEKKO
#define qr0 0
#define qr1 1
#define qr2 2
#define qr3 3
#define qr4 4
#define qr5 5
#define qr6 6
#define qr7 7
#endif

#define U8_MAX 0xFF
#define U16_MAX 0xFFFF
#define U32_MAX 0xFFFFFFFF
#define U64_MAX 0xFFFFFFFFFFFFFFFF
#define S8_MAX 0x7F
#define S16_MAX 0x7FFF
#define S32_MAX 0x7FFFFFFF
#define F32_MAX 3.4028235e38f

#define SQ(x) ((x) * (x))
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
/// Add @p b to @p a, saturating at @p max.
#define SAT_ADD(a, b, max) (((a) + (b) > (max)) ? (max) : (a) + (b))

#ifdef __cplusplus
#ifndef _Static_assert
#define _Static_assert static_assert
#endif
#endif
#ifdef M2CTX
#define STATIC_ASSERT(cond)
#elif defined(__MWERKS__)
#define STATIC_ASSERT(cond)                                                   \
    struct {                                                                  \
        int x[1 - 2 * !(cond)];                                               \
    };
#elif defined(LINT)
#define STATIC_ASSERT(cond) _Static_assert((cond), "(" #cond ") failed")
#else
#define STATIC_ASSERT(cond)
#endif

#if defined(MUST_MATCH) || defined(LINT)
#define ASSERT_SIZE(expr, size) STATIC_ASSERT(sizeof(expr) == size)
#define ASSERT_OFFSET(type, member, offset)                                   \
    STATIC_ASSERT(offsetof(type, member) == offset)
#else
#define ASSERT_SIZE(expr, size)
#define ASSERT_OFFSET(expr, member, offset)
#endif

#define RETURN_IF(cond)                                                       \
    do {                                                                      \
        if ((cond)) {                                                         \
            return;                                                           \
        }                                                                     \
    } while (0)

#if defined(__MWERKS__) && !defined(M2CTX)
#define SDATA __declspec(section ".sdata")
#define DATA __declspec(section ".data")
#define WEAK __declspec(weak)
#define SECTION_INIT __declspec(section ".init")
#define SECTION_CTORS __declspec(section ".ctors")
#define SECTION_DTORS __declspec(section ".dtors")
#define ATTRIBUTE_RESTRICT __restrict
#else
#define SDATA
#define DATA
#define WEAK
#define SECTION_INIT
#define SECTION_CTORS
#define SECTION_DTORS
#define ATTRIBUTE_RESTRICT
#endif

#define M_PI 3.14159265358979323846
#define M_PI_2 (M_PI / 2)

#define M_TAU 6.283185307179586
#define M_PI_3 (M_PI / 3)

#define M_PI_F 3.14159265358979323846F
#define M_TAU_F 6.283185307179586F
#define M_PI_2_F (M_PI_F / 2.0F)
#define M_PI_3_F (M_PI_F / 3.0F)

#define M_PI_L 3.14159265358979323846L
#define M_TAU_L 6.283185307179586L
#define M_PI_2_L (M_PI_L / 2.0L)
#define M_PI_3_L (M_PI_L / 3.0L)

#define SIGNF(x) ((x) > 0.0f ? 1.0f : -1.0f)

#define FLT_EPSILON 1.00000001335e-10F

#define ABS(x) ((x) < 0 ? -(x) : (x))

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(arr) (sizeof(arr) / sizeof((arr)[0]))
#endif

/// @def CONSOLE_ORDER_BEGIN
/// @def CONSOLE_ORDER_END
/// Around types whose bitfields must fall where the console's do: those that
/// view command scripts' words, which the PC's archives keep in the
/// console's byte order, and unions read both as bitfields and as a whole
/// word. On the PC they are stored big-endian.
/// @def SCRIPT_U16
/// @def SCRIPT_S16
/// @def SCRIPT_U32
/// A halfword or word read from (or written to) a script some other way.
/// @def SCRIPT_PTR
/// The command a script command's pointer field refers to: on the PC, the
/// field holds the target's offset from the command, which it begins.
#ifdef TARGET_PC
#define CONSOLE_ORDER_BEGIN _Pragma("scalar_storage_order big-endian")
#define CONSOLE_ORDER_END _Pragma("scalar_storage_order default")
#define SCRIPT_U16(x) __builtin_bswap16(x)
#define SCRIPT_S16(x) ((s16) __builtin_bswap16(x))
#define SCRIPT_U32(x) __builtin_bswap32(x)
#define SCRIPT_PTR(cmd, field) ((void*) ((u8*) (cmd) + (cmd)->field))
#else
#define CONSOLE_ORDER_BEGIN
#define CONSOLE_ORDER_END
#define SCRIPT_U16(x) (x)
#define SCRIPT_S16(x) (x)
#define SCRIPT_U32(x) (x)
#define SCRIPT_PTR(cmd, field) ((cmd)->field)
#endif

/// @def FMADD
/// @def FMSUB
/// @def FNMSUB
/// @def FNMADD
/// @def FMADD_ASSIGN
/// @def FNMSUB_ASSIGN
/// @def FADD_MUL
/// A multiply and an add the console compiled into one fused instruction,
/// rounded once, named after it: FMADD(a, b, c) is a * b + c (fmadd/fmadds),
/// FMSUB is a * b - c, FNMSUB is c - a * b (fnmsub, computed as -(a * b - c),
/// which is -0 where c - a * b would be +0), FNMADD is -(a * b + c). The console build gets the plain expression, which compiles to
/// the same instruction; the PC fuses exactly these and nothing else
/// (-ffp-contract=off), in the expression's precision, so its frames match the
/// console's on every CPU and compiler.
/// FMADD_ASSIGN(x, a, b) is x += a * b fused and FNMSUB_ASSIGN(x, a, b) is
/// x -= a * b fused; FADD_MUL(c, a, b) is c + a * b fused. They expand to
/// exactly that text on the console, for the places where spelling it as
/// FMADD would change how the console compiles them.
#ifdef TARGET_PC
#define TGG_FMA_(a, b, c)                                                      \
    _Generic((a) * (b) + (c), float: __builtin_fmaf, default: __builtin_fma)(   \
        (a), (b), (c))
#define FMADD(a, b, c) TGG_FMA_((a), (b), (c))
#define FMSUB(a, b, c) TGG_FMA_((a), (b), -(c))
#define FNMSUB(a, b, c) (-TGG_FMA_((a), (b), -(c)))
#define FNMADD(a, b, c) (-TGG_FMA_((a), (b), (c)))
#define FMADD_ASSIGN(x, a, b) ((x) = TGG_FMA_((a), (b), (x)))
#define FNMSUB_ASSIGN(x, a, b) ((x) = -TGG_FMA_((a), (b), -(x)))
#define FADD_MUL(c, a, b) TGG_FMA_((a), (b), (c))
#else
#define FMADD(a, b, c) ((a) * (b) + (c))
#define FMSUB(a, b, c) ((a) * (b) - (c))
#define FNMSUB(a, b, c) ((c) - (a) * (b))
#define FNMADD(a, b, c) (-((a) * (b) + (c)))
#define FMADD_ASSIGN(x, a, b) ((x) += (a) * (b))
#define FNMSUB_ASSIGN(x, a, b) ((x) -= (a) * (b))
#define FADD_MUL(c, a, b) ((c) + (a) * (b))
#endif

/// @def FTOU
/// A float converted to unsigned, as the console does it (__cvt_fp2unsigned):
/// a negative is 0, and 2^32 and over is 0xFFFFFFFF. A cast on the PC wraps
/// a negative around instead. The console build gets the plain cast.
#ifdef TARGET_PC
static inline u32 tgg_ftou_(double d)
{
    return d < 0.0 ? 0 : d >= 4294967296.0 ? 0xFFFFFFFF : (u32) d;
}
#define FTOU(x) tgg_ftou_(x)
#else
#define FTOU(x) ((u32) (x))
#endif

/// @def FTOI
/// A float converted to a signed int as the console does it (fctiwz): out of
/// range is 0x7FFFFFFF or 0x80000000, and NaN is 0x80000000. Cast the result
/// to a smaller type to keep its low bits, as the console's code does; a float
/// cast straight to char or short is undefined on the PC once out of range.
/// The console build gets the value unchanged.
#ifdef TARGET_PC
static inline s32 tgg_ftoi_(double d)
{
    return d >= 2147483647.0 ? 0x7FFFFFFF
         : d > -2147483649.0 ? (s32) d
                             : (s32) 0x80000000;
}
#define FTOI(x) tgg_ftoi_(x)
#else
#define FTOI(x) (x)
#endif

#endif
