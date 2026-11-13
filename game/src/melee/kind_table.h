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
#define KIND_TABLE_STATIC(type, name, n)                                       \
    static type name##_vanilla[n];                                             \
    static type* name = name##_vanilla;                                        \
    static int name##_count = (n);                                             \
    static type name##_vanilla[n]
#define KIND_TABLE_COUNT(name) (name##_count)

/* A table as the registries see it (host/registry.c): they point `*table` at
 * a longer copy and set `*count`. A written table is one the game writes while
 * it runs, so its copy is simulation state. */
typedef struct KindTable {
    const char* name;
    void** table;
    void* vanilla;
    int* count;
    unsigned row;
    unsigned char written;
    int vanilla_count; /* its length with nothing added */
} KindTable;
#define KIND_TABLE_INFO(name, written)                                         \
    { #name, (void**) &name, (void*) name##_vanilla, &name##_count,                    \
      (unsigned) sizeof(name##_vanilla[0]), written,                                    \
      (int) (sizeof(name##_vanilla) / sizeof(name##_vanilla[0])) }

/* A field of a record by its name in the game's headers (a manifest
 * fighter's "attributes"): f float, i int, b byte */
typedef struct KindField {
    const char* name;
    unsigned short offset;
    char type;
} KindField;
#else
#define KIND_TABLE_EXTERN(type, name, n) extern type name[n]
#define KIND_TABLE(type, name, n) type name[n]
#define KIND_TABLE_STATIC(type, name, n) static type name[n]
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
/* Functions (ftdata.c), so mods reach them as they reach any game function */
int ftKind_Count(void);
int ftKind_Code(int kind);
#define FT_KIND_COUNT ftKind_Count()
#define FT_CODE(kind) ftKind_Code(kind)
#else
#define FT_KIND_COUNT Ft_Kind_Max
#define FT_CODE(kind) (kind)
#endif

/*
 * Character kinds (CharacterKind: what the character select, a match's
 * players and the results use), the same way: CH_KIND_COUNT, and CH_CODE(ckind)
 * the vanilla character an added one plays as. An added character's number
 * is its fighter's (0x22 up).
 */
#ifdef TARGET_PC
int chKind_Count(void);
int chKind_Code(int ckind);
#define CH_KIND_COUNT chKind_Count()
#define CH_CODE(ckind) chKind_Code(ckind)
/* Whether the character is one a mod added: it has no records on the card.
 * Its VS records are kept beside the card instead (host/saves.c): its stats
 * (NULL past the added ones), that it was played, KOs between two characters
 * when either is added, its play time under a name tag. */
#define CH_ADDED(ckind) ((int) (ckind) > ChKind_Max)
struct GmStats* host_saves_stats(int ckind);
void host_saves_played(int ckind);
void host_saves_kos(int killer, int victim, int count);
void host_saves_play_time(int tag, int ckind, unsigned seconds);
#else
#define CH_KIND_COUNT ChKind_Max
#define CH_CODE(ckind) (ckind)
#define CH_ADDED(ckind) 0
#endif

/*
 * Stage kinds, the same way. GrKind picks a stage's StageData and file; StKind is
 * what the stage select, a match's rules and Slippi use, and stage_id_map turns
 * it into a GrKind. GR_KIND_COUNT and ST_KIND_COUNT are how many there are;
 * GR_CODE(grkind) and ST_CODE(stkind) are the vanilla stage one behaves as, for
 * every "is this Final Destination?" in the game.
 */
#ifdef TARGET_PC
int grKind_Count(void);
int grKind_Code(int grkind);
int stKind_Count(void);
int stKind_Code(int stkind);
#define GR_KIND_COUNT grKind_Count()
#define GR_CODE(grkind) grKind_Code(grkind)
#define ST_KIND_COUNT stKind_Count()
#define ST_CODE(stkind) stKind_Code(stkind)
#else
#define GR_KIND_COUNT GR_KIND_VANILLA
#define GR_CODE(grkind) (grkind)
#define ST_KIND_COUNT ST_KIND_VANILLA
#define ST_CODE(stkind) (stkind)
#endif
/* The vanilla counts: GrKind up to Figure3, and stage_id_map's rows */
#define GR_KIND_VANILLA 0x47
#define ST_KIND_VANILLA 286

/*
 * Menu art. Where the game picks a character's frame of a menu texture, an
 * added character with its own art marks the texture object, CH_ART(tobj, what,
 * ckind), and drawing shows the art instead (host/registry.c). The frame the
 * game picked, its base's, shows for one without. The mark is a number, so it
 * rolls back with the object and is the same on every machine.
 */
enum { CH_ART_ICON, CH_ART_PORTRAIT, CH_ART_STOCK, CH_ART_RESULT_NAME };
#ifdef TARGET_PC
int host_art_id(int what, int ckind);
int host_art_player(int what, int player, int ckind);
#define CH_ART(tobj, what, ckind) ((tobj)->tgg_art = host_art_id((what), (ckind)))
/* A player's: their added costume's art (a costume pick on the select), else
 * their character's */
#define CH_ART_PLAYER(tobj, what, player, ckind)                               \
    ((tobj)->tgg_art = host_art_player((what), (player), (ckind)))
#else
#define CH_ART(tobj, what, ckind) ((void) 0)
#define CH_ART_PLAYER(tobj, what, player, ckind) ((void) 0)
#endif

#endif
