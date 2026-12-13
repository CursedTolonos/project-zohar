#ifndef INCLUDE_MAIN_GAME_RADAR_H
#define INCLUDE_MAIN_GAME_RADAR_H

#include "shared.h"

/* What GameRadarDraw takes: the radar's position in pixels of the picture, its depth, and
 * the color of the picture, whose alpha the radar's fade scales. */
struct RadarOrigin {
    int x, y, depth;
    u8 red, green, blue, alpha;
};

/* Functions and data used by other translation units. */
int x1_CheckActorExist(Actor *x1_actor);
void x1_GameRadarInit(void);
void x1_radar_avoid_minimap(int *x, int *y);
void x1_GameRadarDraw(struct RadarOrigin *origin);
/* Draws the radar once more as the last logic frame drew it, for a frame that starts none. */
void x1_GameRadarDrawAgain(void);
/* A logic frame begins: the radar is drawn again only if this one draws it. */
void x1_GameRadarLogicFrame(void);

#endif /* INCLUDE_MAIN_GAME_RADAR_H */
