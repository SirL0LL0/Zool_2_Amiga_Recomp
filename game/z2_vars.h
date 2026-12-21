/* z2_vars.h - the game's variables and routines for each version (game/z2_vars.c). */
#ifndef Z2_VARS_H
#define Z2_VARS_H
#include <stdint.h>

typedef struct {
    const char *version;
    uint32_t game_list, cop_loc;        /* the game's copper list; COP_LOC (0: the game writes COP1LC itself) */
    uint32_t mainguy_on;                /* byte: Zool is in the level */
    uint32_t zool_move, zool_face;      /* word: Zool's state (3 = gripping a wall); byte: facing right (!= 0) */
    uint32_t energy, lives, time;       /* words */
    uint32_t level_num;                 /* byte: the world (STAGE_NUM, the stage, is the byte after) */
    uint32_t cheat;                     /* word: the game's own cheat bits (CHEAT) */
    /* SKIP_STG: END_OF_STG.w = -1, FADECOL_ON.b = 0, FADE_CNT.w = $20, ENDICON_ON.b = 0 */
    uint32_t end_of_stg, fadecol_on, fade_cnt, endicon_on;
    uint32_t after_level_select;        /* the instruction after `jsr` of the new game's world choice */
} z2_vars_t;

/* the variables of the running version (NULL if unknown) */
const z2_vars_t *z2_vars(void);
/* Zool is in a level (the game's copper list on screen and Zool on) */
int z2_in_level(void);

#endif
