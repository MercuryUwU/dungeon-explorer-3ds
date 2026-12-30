// The guide: finds the way through the room to the exit, lock or switch that leads on in the story. See way.c.
#pragma once
#include <stdint.h>
enum { AT_NONE, AT_EXIT, AT_THING, AT_ENEMY };
typedef struct {
    int kind;                                                      // AT_...: what x, y (place in the game's world) is
    int x, y, dir;                                                 // dir of an exit: 0 stairs or door, 1 left, 2 right, 3 top, 4 bottom
    char what[40], where[48];                                      // the two lines of the NEXT box
    int ntrail; uint16_t trail[96];                                // cells of the way: row * cols + column
} Way;
extern Way g_way;
int  way_poll(int who, int keys);                                  // 1 = something changed
const char *way_place(void);                                       // name of the place, for the title line
