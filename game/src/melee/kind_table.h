#ifndef MELEE_KIND_TABLE_H
#define MELEE_KIND_TABLE_H

/*
 * A table with a row per fighter (or stage) kind, which the port's
 * registries can lengthen (tgg-melee-goals/registries-plan.md).
 *
 * On the console it is the original array. On the port the array is
 * `name##_vanilla`, and `name` is a pointer to it, so every `name[kind]` in
 * the game reads as written; with added fighters the port points `name` at a
 * longer copy before the first scene. `name##_count` is its length: use
 * KIND_TABLE_COUNT(name), never sizeof, which on the port is a pointer's.
 *
 *     KIND_TABLE_EXTERN(HSD_GObjEvent, ftData_OnLoad, Ft_Kind_Max);   // a header
 *     KIND_TABLE(HSD_GObjEvent, ftData_OnLoad, Ft_Kind_Max) = { ... }; // its file
 */
#ifdef TARGET_PC
#define KIND_TABLE_EXTERN(type, name, n)                                       \
    extern type name##_vanilla[n];                                             \
    extern type* name;                                                         \
    extern int name##_count
#define KIND_TABLE(type, name, n)                                              \
    extern type name##_vanilla[n];                                             \
    type* name = name##_vanilla;                                               \
    int name##_count = (n);                                                    \
    type name##_vanilla[n]
#define KIND_TABLE_COUNT(name) (name##_count)
#else
#define KIND_TABLE_EXTERN(type, name, n) extern type name[n]
#define KIND_TABLE(type, name, n) type name[n]
#define KIND_TABLE_COUNT(name) (sizeof(name) / sizeof((name)[0]))
#endif

/*
 * Fighter kinds. FT_KIND_COUNT is how many there are: Ft_Kind_Max on the
 * console, and on the port Ft_Kind_Max with no added fighters. FT_CODE(kind)
 * is the vanilla fighter a kind behaves as, for every "is this Mario?" in the
 * game: the kind itself for a vanilla one, its base for an added one (the
 * port fills ftKind_codes); a kind out of range, like none, is itself.
 */
#ifdef TARGET_PC
extern int ftKind_count;
extern const unsigned char* ftKind_codes;
static inline int ftKind_Code(int kind)
{
    return (unsigned) kind < (unsigned) ftKind_count ? ftKind_codes[kind] : kind;
}
#define FT_KIND_COUNT ftKind_count
#define FT_CODE(kind) ftKind_Code(kind)
#else
#define FT_KIND_COUNT Ft_Kind_Max
#define FT_CODE(kind) (kind)
#endif

#endif
