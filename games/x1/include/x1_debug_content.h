/* The game's debug content: its panels, actions, watch values and detectors, declared through
 * zohar/zdbg_content.h. */
#ifndef X1_DEBUG_CONTENT_H
#define X1_DEBUG_CONTENT_H

#include <stddef.h>

/* Declares everything once per session: the module's register_debug. */
void x1_debug_register(void);
/* The layers of the debug drawing in the world (x1_debug_world.c). */
void x1_debug_world_register(void);
/* Where the current scene's script goes from a floor script area (event 0, number = the area)
 * or an event locator pair (event 1, number = the pair), as "cf0241:5 / ev1900". Returns 0 and
 * an empty text when it goes nowhere or the script cannot be read. */
int x1_debug_world_exit_text(int event, int number, char *out, size_t size);
/* Whether the same scene handler contains a transition the script reader can identify. */
int x1_debug_world_has_exit(int event, int number);
/* What the character in an actor slot is, as the Characters layer shows it, in a few lines: slot,
 * id and class, position and facing, its battle unit, and the script threads that drive it or wait
 * for it (as the layer x1.script_actors finds them). For the pick tool. */
void x1_debug_world_actor_text(int slot, char *out, size_t size);

#endif
