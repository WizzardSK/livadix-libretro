/* CD images in MAME's CHD format (src/core/chd_image.h), read with libchdr,
 * and hard disks in it, unpacked. */
#define _FILE_OFFSET_BITS 64
#define _POSIX_C_SOURCE 200809L
#include "chd_image.h"
#include "disk.h"

#include <libchdr/chd.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#define seek64(f, at) _fseeki64(f, (__int64)(at), SEEK_SET)
#else
#define seek64(f, at) fseeko(f, (off_t)(at), SEEK_SET)
#endif

#define FRAME 2448u         /* a CD frame in a CHD: 2352 bytes of sector and 96 of subcode */
#define MAX_TRACKS 99u

struct mc_chd {
    chd_file *file;
    FILE *stream;       /* a frontend's file (mc_file_open_hook), which chd_close leaves open */
    uint8_t *hunk;
    uint32_t hunk_bytes, hunks, loaded;     /* `loaded`: the hunk in `hunk`, UINT32_MAX none */
    unsigned ntracks;
    mc_chd_track t[MAX_TRACKS];
};

static const struct { const char *type; unsigned bytes, skip; int audio; } types[] = {
    {"MODE1", 2048, 0, 0}, {"MODE1/2048", 2048, 0, 0}, {"MODE1_RAW", 2352, 16, 0}, {"MODE1/2352", 2352, 16, 0},
    {"MODE2_FORM1", 2048, 0, 0}, {"MODE2/2048", 2048, 0, 0}, {"MODE2", 2336, 8, 0}, {"MODE2/2336", 2336, 8, 0},
    {"MODE2_FORM_MIX", 2336, 8, 0}, {"MODE2_RAW", 2352, 24, 0}, {"MODE2/2352", 2352, 24, 0}, {"AUDIO", 2352, 0, 1},
};

static const char *read_tracks(mc_chd *c) {
    uint32_t at = 0;
    for (unsigned i = 0; i < MAX_TRACKS; i++) {
        char text[256] = "", type[32] = "", subtype[32] = "", pgtype[32] = "", pgsub[32] = "";
        int number = 0, frames = 0, pregap = 0, postgap = 0;
        uint32_t length = 0;
        if (chd_get_metadata(c->file, CDROM_TRACK_METADATA2_TAG, i, text, sizeof text - 1, &length, NULL, NULL) == CHDERR_NONE) {
            if (sscanf(text, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d PREGAP:%d PGTYPE:%31s PGSUB:%31s POSTGAP:%d",
                       &number, type, subtype, &frames, &pregap, pgtype, pgsub, &postgap) != 8)
                return "The CHD's track list cannot be read";
        } else if (chd_get_metadata(c->file, CDROM_TRACK_METADATA_TAG, i, text, sizeof text - 1, &length, NULL, NULL) == CHDERR_NONE) {
            if (sscanf(text, "TRACK:%d TYPE:%31s SUBTYPE:%31s FRAMES:%d", &number, type, subtype, &frames) != 4)
                return "The CHD's track list cannot be read";
        } else break;
        const uint64_t room = (uint64_t)c->hunks * (c->hunk_bytes / FRAME);
        if (frames <= 0 || pregap < 0 || (uint64_t)at + (uint32_t)frames > room) return "The CHD's track list does not fit its data";
        mc_chd_track *t = &c->t[c->ntracks++];
        size_t k = 0;
        while (k < sizeof types / sizeof *types && strcmp(types[k].type, type)) k++;
        if (k == sizeof types / sizeof *types) return "The CHD has a track type Livadix does not read";
        t->number = (unsigned)number;
        t->audio = types[k].audio;
        t->bytes = types[k].bytes;
        t->skip = types[k].skip;
        t->pregap = (uint32_t)pregap;
        /* A pregap type starting with V: the pregap is in the image, among the track's frames. */
        const uint32_t stored = pgtype[0] == 'V' ? (uint32_t)pregap : 0;
        if (stored >= (uint32_t)frames) return "The CHD's track list does not fit its data";
        t->first = at + stored;
        t->frames = (uint32_t)frames - stored;
        at += ((uint32_t)frames + 3u) & ~3u;     /* tracks are padded to four frames */
    }
    return c->ntracks ? NULL : "The CHD is not a CD";
}

mc_chd *mc_chd_open(const char *path, const char **problem) {
    mc_chd *c = calloc(1, sizeof *c);
    if (!c) { *problem = "Out of memory"; return NULL; }
    c->loaded = UINT32_MAX;
    chd_error e;
    if (mc_path_is_uri(path)) {     /* through the frontend: libchdr reads the stream */
        c->stream = mc_file_open(path, "rb");
        e = c->stream ? chd_open_file(c->stream, CHD_OPEN_READ, NULL, &c->file) : CHDERR_FILE_NOT_FOUND;
    } else
        e = chd_open(path, CHD_OPEN_READ, NULL, &c->file);
    if (e != CHDERR_NONE) {
        *problem = e == CHDERR_REQUIRES_PARENT ? "The CHD needs its parent, which Livadix does not support" : "Cannot open the CHD";
        c->file = NULL;
        mc_chd_close(c);
        return NULL;
    }
    const chd_header *h = chd_get_header(c->file);
    c->hunk_bytes = h->hunkbytes;
    c->hunks = h->totalhunks;
    if (!c->hunk_bytes || c->hunk_bytes % FRAME) *problem = "The CHD is not a CD";
    else if (!(c->hunk = malloc(c->hunk_bytes))) *problem = "Out of memory";
    else *problem = read_tracks(c);
    if (*problem) { mc_chd_close(c); return NULL; }
    return c;
}

void mc_chd_close(mc_chd *c) {
    if (!c) return;
    if (c->file) chd_close(c->file);
    if (c->stream) fclose(c->stream);
    free(c->hunk);
    free(c);
}
unsigned mc_chd_tracks(const mc_chd *c) { return c->ntracks; }
const mc_chd_track *mc_chd_track_at(const mc_chd *c, unsigned i) { return &c->t[i]; }

int mc_chd_read(mc_chd *c, uint32_t frame, unsigned offset, unsigned count, void *buffer) {
    const uint32_t per = c->hunk_bytes / FRAME, hunk = frame / per;
    if (hunk >= c->hunks || offset > FRAME || count > FRAME - offset) return 0;
    if (hunk != c->loaded) {
        c->loaded = UINT32_MAX;
        if (chd_read(c->file, hunk, c->hunk) != CHDERR_NONE) return 0;
        c->loaded = hunk;
    }
    memcpy(buffer, c->hunk + (size_t)(frame % per) * FRAME + offset, count);
    return 1;
}

/* The hard disk in the CHD as a raw image. It is written beside its final
 * name and renamed when whole; empty hunks are left as holes. */
const char *mc_chd_unpack_disk(const char *path, const char *image) {
    char part[4200], text[256] = "";
    uint32_t length = 0;
    chd_file *file = NULL;
    const chd_error e = chd_open(path, CHD_OPEN_READ, NULL, &file);
    if (e != CHDERR_NONE)
        return e == CHDERR_REQUIRES_PARENT ? "The CHD needs its parent, which Livadix does not support" : "Cannot open the CHD";
    const chd_header *h = chd_get_header(file);
    const char *problem = NULL;
    uint8_t *hunk = NULL;
    FILE *out = NULL;
    if (chd_get_metadata(file, HARD_DISK_METADATA_TAG, 0, text, sizeof text - 1, &length, NULL, NULL) != CHDERR_NONE)
        problem = "The CHD is not a hard disk";
    else if (!h->hunkbytes || !h->logicalbytes || !(hunk = malloc(h->hunkbytes))) problem = "Out of memory";
    else if ((size_t)snprintf(part, sizeof part, "%s.part", image) >= sizeof part || !(out = fopen(part, "wb")))
        problem = "Cannot write the disk image";
    for (uint64_t at = 0; !problem && at < h->logicalbytes; at += h->hunkbytes) {
        const uint64_t left = h->logicalbytes - at;
        const size_t n = left < h->hunkbytes ? (size_t)left : h->hunkbytes;
        if (chd_read(file, (uint32_t)(at / h->hunkbytes), hunk) != CHDERR_NONE) { problem = "The CHD is damaged"; break; }
        const int last = left <= h->hunkbytes, empty = !hunk[0] && !memcmp(hunk, hunk + 1, n - 1);
        if (empty && !last) continue;
        if (seek64(out, at) || fwrite(hunk, 1, n, out) != n) problem = "Cannot write the disk image; is the drive full?";
    }
    if (out && fclose(out) && !problem) problem = "Cannot write the disk image; is the drive full?";
    if (out && !problem && rename(part, image)) problem = "Cannot write the disk image";
    if (out && problem) remove(part);
    free(hunk);
    chd_close(file);
    return problem;
}
