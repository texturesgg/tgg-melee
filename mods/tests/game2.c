/* A second file with a static named like one in game.c, so the plain name
 * "level" is ambiguous. */
static int level = 7;

int game2_level(void)
{
    return level;
}

void set_level2(int value)
{
    level = value;
}
