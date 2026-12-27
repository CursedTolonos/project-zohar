/* Flash playback session (zohar --flash): runs A Missing Year (or another user-supplied SWF
 * folder) inside an isolated process using zohar-flash, zr_gpu_present, za_dev and RmlUi. */
#ifndef ZOHAR_APP_FLASH_SESSION_H
#define ZOHAR_APP_FLASH_SESSION_H

struct AppArgs;

int app_run_flash_session(const AppArgs &args);

#endif
