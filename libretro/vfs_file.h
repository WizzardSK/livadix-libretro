/* The frontend's VFS for the paths only it can open (vfs_file.c). */
#ifndef LIVADIX_VFS_FILE_H
#define LIVADIX_VFS_FILE_H
#include "libretro.h"

/* Asks the frontend for its VFS (version 3) and, where stdio can wrap it,
 * routes mc_file_open's "scheme://" paths through it. */
void livadix_vfs_init(retro_environment_t environ_cb);

#endif
