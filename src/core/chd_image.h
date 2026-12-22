/* CD images in MAME's CHD format, as disk.c reads them. The reader is
 * outside the core library (libretro/chd_image.c, on libchdr); it is there
 * when MC_CHD is defined. */
#ifndef MC_CHD_IMAGE_H
#define MC_CHD_IMAGE_H

#include <stdint.h>

typedef struct mc_chd mc_chd;
typedef struct mc_chd_track {
    unsigned number;
    int audio;
    unsigned bytes, skip;       /* a frame's length in the image, the data's offset in it */
    uint32_t first;             /* the image's frame that INDEX 01 is */
    uint32_t pregap, frames;    /* frames before INDEX 01 on the disc, and from it on */
} mc_chd_track;

/* NULL with *problem set when the file is not a CD in a CHD. */
mc_chd *mc_chd_open(const char *path, const char **problem);
void mc_chd_close(mc_chd *chd);
unsigned mc_chd_tracks(const mc_chd *chd);
const mc_chd_track *mc_chd_track_at(const mc_chd *chd, unsigned i);
/* `count` bytes from byte `offset` of an image frame; 0 when it cannot be read.
 * Audio samples are big-endian. */
int mc_chd_read(mc_chd *chd, uint32_t frame, unsigned offset, unsigned count, void *buffer);
/* Writes the hard disk in a CHD as the raw image `image`. NULL, or what went wrong. */
const char *mc_chd_unpack_disk(const char *path, const char *image);

#endif
