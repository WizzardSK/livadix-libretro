/* livadix_libretro: the Bandai Pippin and every Macintosh model of Livadix
 * (src/core/models.c) as a libretro core.
 *
 * The machine interface (src/core/machine.h) has no wall clock and no SDL;
 * this file runs it one sixtieth of a second of guest time per retro_run and
 * passes the picture, the sound, the input and the discs through. */
#include "chd_image.h"
#include "hfs.h"
#include "libretro.h"

#include "machine.h"
#include "romdb.h"
#include "vfs_file.h"
#include "../src/app/shutdown.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define FPS 60
#define FRAME_TIME (MC_C15M_HZ / FPS)
#define OUT_RATE 44100
#define MAX_DISCS 16
#define PATH_MAX_ MC_CONFIG_PATH
#ifdef _WIN32
#define SEP "\\"
#else
#define SEP "/"
#endif

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;
static retro_log_printf_t log_cb;

static mc_machine *machine;
static mc_config config;
static mc_rom_index roms;
static uint8_t *rom_image;
static size_t rom_size;

static char discs[MAX_DISCS][PATH_MAX_];
static unsigned disc_count, disc_index;
static int disc_inside = -1;     /* the disc last put into the drive */
static bool tray_open;

static uint32_t *picture;
static size_t picture_pixels;
static unsigned picture_w = 640, picture_h = 480;
static uint64_t deadline;
static bool powered_off;         /* the machine switched itself off or failed */

static struct { bool startup_sound, jit, macintosh, g3, quadra, automatic, mac_accelerator; unsigned ram_mb, trackball, mac_ram_mb, mac_mhz; int rom;
                const mc_model *model; /* any other model of the Machine option (NULL: the Pippin or one of the three above) */
} option;
enum { ROM_AUTO, ROM_RETAIL, ROM_DEVELOPMENT };

static void fallback_log(enum retro_log_level level, const char *format, ...) {
    va_list list;
    (void)level;
    va_start(list, format);
    vfprintf(stderr, format, list);
    va_end(list);
}

static void message(const char *text) {
    struct retro_message m = {text, 6 * FPS};
    log_cb(RETRO_LOG_ERROR, "[Livadix] %s\n", text);
    environ_cb(RETRO_ENVIRONMENT_SET_MESSAGE, &m);
}

/* --- options -------------------------------------------------------------------- */

static struct retro_core_option_v2_category categories[] = {
    {"system", "System", "The machine and its processor."},
    {"pippin", "Pippin", "The console: its ROM and memory."},
    {"macintosh", "Macintosh", "The Quadra 605, the Power Macintosh 6100 and the G3: their memory and speed."},
    {"input", "Input", "The Applejack controller and the mouse."},
    {NULL, NULL, NULL},
};
static struct retro_core_option_v2_definition definitions[] = {
    {"livadix_machine", "Machine (Restart)", "Machine (Restart)",
     "The Bandai Pippin console, or a Macintosh for Macintosh CDs and floppies: the Quadra 605 (a 68040, System 7.1 to 8.1) for older "
     "programs, the Power Macintosh 6100 (System 7.1.2 to 9.1) or, for later programs, the G3 (Mac OS 8 to 9.2), or any other model "
     "Livadix emulates, from the Macintosh 128K on. A Macintosh needs its ROM in system/livadix, and a hard disk image with a System: "
     "macintosh.img (Quadra 605 and 6100), macintosh-g3.img (G3), and for another model <model>.img (its key, such as mac-plus.img), "
     "else macintosh.img. A model without a hard disk starts from a start-up floppy or CD. The other models run with their own memory "
     "and clock. Macintosh (Automatic) picks one of the three for the disc: the G3 for a Mac OS Extended disc (when its ROM and "
     "disk are there), the 6100 for a disc whose programs are PowerPC-only (or, with only installers on it, from 1997 on), else the Quadra 605. A Macintosh has no save states.",
     NULL, "system", {{"pippin", "Bandai Pippin"}, {"macintosh_auto", "Macintosh (Automatic)"}, {"macintosh_quadra", "Macintosh Quadra 605"}, {"macintosh", "Power Macintosh 6100"}, {"macintosh_g3", "Power Macintosh G3"}, {NULL, NULL}}, "pippin"},
    {"livadix_rom", "Console ROM (Restart)", "Console ROM (Restart)",
     "The retail ROM starts only the discs Apple signed, as the console did. The development ROM starts any Pippin disc. "
     "Automatic takes the retail ROM, and the development ROM when the retail one is missing.",
     NULL, "system",
     {{"auto", "Automatic"}, {"retail", "Retail (Kinka 1.0)"}, {"development", "Development"}, {NULL, NULL}}, "auto"},
    {"livadix_memory", "Memory (Restart)", "Memory (Restart)",
     "The console has 6 MB; the larger sizes are those of its memory expansions. Some titles need 9 MB (Gadget, Internet Kit 2.0).",
     NULL, "system",
     {{"5", "5 MB"}, {"6", "6 MB"}, {"7", "7 MB"}, {"9", "9 MB"}, {"13", "13 MB"}, {"21", "21 MB"}, {NULL, NULL}}, "6"},
    {"livadix_quadra_memory", "Quadra Memory (Restart)", "Quadra Memory (Restart)",
     "The memory of the Quadra 605.", NULL, "macintosh",
     {{"4", "4 MB"}, {"8", "8 MB"}, {"20", "20 MB"}, {"36", "36 MB"}, {NULL, NULL}}, "36"},
    {"livadix_quadra_speed", "Quadra Processor Speed (Restart)", "Quadra Processor Speed (Restart)",
     "The clock of the Quadra 605's 68LC040. More needs a faster host.", NULL, "macintosh",
     {{"25", "25 MHz (Original)"}, {"33", "33 MHz"}, {"40", "40 MHz"}, {"66", "66 MHz"}, {NULL, NULL}}, "25"},
    {"livadix_mac_memory", "6100 Memory (Restart)", "6100 Memory (Restart)",
     "The memory of the Power Macintosh 6100.", NULL, "macintosh",
     {{"8", "8 MB"}, {"16", "16 MB"}, {"24", "24 MB"}, {"40", "40 MB"}, {"72", "72 MB"}, {NULL, NULL}}, "40"},
    {"livadix_mac_speed", "6100 Processor Speed (Restart)", "6100 Processor Speed (Restart)",
     "The clock of the Power Macintosh 6100's PowerPC 601. More needs a faster host.", NULL, "macintosh",
     {{"60", "60 MHz (Original)"}, {"80", "80 MHz"}, {"100", "100 MHz"}, {"150", "150 MHz"}, {"200", "200 MHz"}, {NULL, NULL}}, "60"},
    {"livadix_g3_memory", "G3 Memory (Restart)", "G3 Memory (Restart)",
     "The memory of the Power Macintosh G3.", NULL, "macintosh",
     {{"32", "32 MB"}, {"64", "64 MB"}, {"128", "128 MB"}, {"256", "256 MB"}, {NULL, NULL}}, "128"},
    {"livadix_g3_speed", "G3 Processor Speed (Restart)", "G3 Processor Speed (Restart)",
     "The clock of the Power Macintosh G3's PowerPC 750. The original's 266 MHz need a fast host; when the sound stutters, take less.",
     NULL, "macintosh",
     {{"80", "80 MHz"}, {"120", "120 MHz"}, {"160", "160 MHz"}, {"200", "200 MHz"}, {"266", "266 MHz (Original)"}, {NULL, NULL}}, "120"},
    {"livadix_model_memory", "Other Models' Memory (Restart)", "Other Models' Memory (Restart)",
     "The memory of a model the three options above do not cover. The model's own takes what standalone Livadix gives it, which on "
     "some is too little for System 7.5 and later; a larger size gets the largest the model takes up to it.",
     NULL, "macintosh",
     {{"default", "Model's Own"}, {"8", "8 MB"}, {"16", "16 MB"}, {"32", "32 MB"}, {"64", "64 MB"}, {"128", "128 MB"}, {"256", "256 MB"},
      {"max", "Largest It Takes"}, {NULL, NULL}}, "default"},
    {"livadix_mac_68k", "Fast 68k Code (Restart)", "Fast 68k Code (Restart)",
     "Run programs and System parts written for 68k Macintoshes on Livadix's own 68k processor instead of the emulator in the ROM: faster.",
     NULL, "macintosh", {{"enabled", NULL}, {"disabled", NULL}, {NULL, NULL}}, "enabled"},
    {"livadix_startup_sound", "Start-up Sound (Restart)", "Start-up Sound (Restart)",
     "Play the machine's start-up sound.", NULL, "system",
     {{"enabled", NULL}, {"disabled", NULL}, {NULL, NULL}}, "enabled"},
    {"livadix_jit", "CPU Translator (Restart)", "CPU Translator (Restart)",
     "Translate PowerPC code to the host's. Without it the processor is interpreted: slower, with the same results.",
     NULL, "system", {{"enabled", NULL}, {"disabled", NULL}, {NULL, NULL}}, "enabled"},
    {"livadix_trackball_speed", "Trackball Speed", "Trackball Speed",
     "How fast the left analog stick turns the Applejack's trackball or moves the Macintosh's mouse.", NULL, "input",
     {{"25", "25%"}, {"50", "50%"}, {"75", "75%"}, {"100", "100%"}, {"150", "150%"}, {"200", "200%"}, {"300", "300%"}, {NULL, NULL}},
     "100"},
    {NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL},
};
static struct retro_core_options_v2 options_v2 = {categories, definitions};

/* The Machine option's values: the Pippin and the three Macintoshes of
 * the first version (their keys stay, for saved option files), then every
 * other model Livadix emulates. */
static void add_models(void) {
    struct retro_core_option_value *values = definitions[0].values;
    size_t n = 0;
    while (values[n].value) n++;
    for (size_t i = 0; i < mc_model_count(); i++) {
        const mc_model *m = mc_model_entry(i);
        if (m->console || mc_model_builtin(m) || !mc_machine_emulated(m) || !strcmp(m->key, "quadra-605") ||
            !strcmp(m->key, "power-macintosh-6100") || !strcmp(m->key, "power-macintosh-g3"))
            continue;
        if (n + 1 >= RETRO_NUM_CORE_OPTION_VALUES_MAX) break;
        values[n].value = m->key;
        values[n].label = m->name;
        n++;
    }
    values[n].value = values[n].label = NULL;
}

static void set_options(void) {
    unsigned version = 0;
    static bool models_added;
    if (!models_added) { add_models(); models_added = true; }
    if (environ_cb(RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION, &version) && version >= 2) {
        environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &options_v2);
        return;
    }
    static struct retro_variable variables[sizeof definitions / sizeof *definitions];
    static char text[sizeof definitions / sizeof *definitions][4096];   /* the Machine option lists over 100 models */
    for (size_t i = 0; definitions[i].key; i++) {
        size_t n = (size_t)snprintf(text[i], sizeof text[i], "%s; %s", definitions[i].desc, definitions[i].default_value);
        for (size_t v = 0; definitions[i].values[v].value && n < sizeof text[i]; v++)
            if (strcmp(definitions[i].values[v].value, definitions[i].default_value))
                n += (size_t)snprintf(text[i] + n, sizeof text[i] - n, "|%s", definitions[i].values[v].value);
        variables[i].key = definitions[i].key;
        variables[i].value = text[i];
    }
    environ_cb(RETRO_ENVIRONMENT_SET_VARIABLES, variables);
}

static const char *get_option(const char *key, const char *fallback) {
    struct retro_variable v = {key, NULL};
    return environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &v) && v.value ? v.value : fallback;
}

static const char *auto_machine = "macintosh_quadra";  /* what Macintosh (Automatic) picked */

static void read_options(void) {
    const char *rom = get_option("livadix_rom", "auto");
    option.rom = !strcmp(rom, "retail") ? ROM_RETAIL : !strcmp(rom, "development") ? ROM_DEVELOPMENT : ROM_AUTO;
    option.ram_mb = (unsigned)atoi(get_option("livadix_memory", "6"));
    option.startup_sound = strcmp(get_option("livadix_startup_sound", "enabled"), "disabled") != 0;
    option.jit = strcmp(get_option("livadix_jit", "enabled"), "disabled") != 0;
    option.trackball = (unsigned)atoi(get_option("livadix_trackball_speed", "100"));
    const char *model = get_option("livadix_machine", "pippin");
    option.automatic = !strcmp(model, "macintosh_auto");
    if (option.automatic) model = auto_machine;
    option.g3 = !strcmp(model, "macintosh_g3");
    option.quadra = !strcmp(model, "macintosh_quadra");
    option.model = NULL;
    if (!option.g3 && !option.quadra && strcmp(model, "macintosh") && strcmp(model, "pippin")) {
        const mc_model *m = mc_model_find(model);
        if (m && !m->console && mc_machine_emulated(m)) option.model = m;
    }
    option.macintosh = option.g3 || option.quadra || option.model || !strcmp(model, "macintosh");
    option.mac_ram_mb = (unsigned)atoi(option.g3 ? get_option("livadix_g3_memory", "128") :
                                       option.quadra ? get_option("livadix_quadra_memory", "36") : get_option("livadix_mac_memory", "40"));
    option.mac_mhz = (unsigned)atoi(option.g3 ? get_option("livadix_g3_speed", "120") :
                                     option.quadra ? get_option("livadix_quadra_speed", "25") : get_option("livadix_mac_speed", "60"));
    option.mac_accelerator = strcmp(get_option("livadix_mac_68k", "enabled"), "disabled") != 0;
    if (option.model) {     /* 0: the model's own; else the largest whole-MB size it takes up to the one asked */
        const char *want = get_option("livadix_model_memory", "default");
        uint32_t kb[64];
        const size_t count = mc_machine_ram_sizes(option.model, kb, sizeof kb / sizeof *kb);
        const uint32_t limit = !strcmp(want, "max") ? UINT32_MAX : (uint32_t)atoi(want) * 1024u;
        uint32_t best = 0, least = 0;
        for (size_t i = 0; limit && i < count; i++) {
            if (kb[i] % 1024) continue;
            if (!least || kb[i] < least) least = kb[i];
            if (kb[i] <= limit && kb[i] > best) best = kb[i];
        }
        option.mac_ram_mb = (best ? best : least) / 1024;
    }
}

/* --- the ROM -------------------------------------------------------------------- */

#define ROM_SIZE 0x400000u
#define ROM_RETAIL_SUM 0x2BEF21B7u
#define ROM_DEVELOPMENT_SUM 0x2BF65931u
#define ROM_MACINTOSH_SUM 0x9FEB69B3u
#define ROM_G3_SUM 0x78F57389u
#define ROM_QUADRA_SUM 0xFF7439EEu   /* 1 MB */
#define ROM_QUADRA_SIZE 0x100000u

static uint8_t *read_file(const char *path, size_t want) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    uint8_t *data = malloc(want + 1);
    const size_t n = data ? fread(data, 1, want + 1, f) : 0;
    fclose(f);
    if (n == want) return data;
    free(data);
    return NULL;
}

/* The retail ROM as MAME's set holds it: a dump per chip, each a 16-bit
 * lane of the 64-bit bus with the bytes of its words swapped. */
static uint8_t *join_chips(const char *folder) {
    static const char *const chips[4] = {"341s0254.u4", "341s0253.u3", "341s0252.u2", "341s0251.u1"};
    uint8_t *rom = malloc(ROM_SIZE);
    if (!rom) return NULL;
    for (unsigned lane = 0; lane < 4; lane++) {
        char path[PATH_MAX_];
        if ((size_t)snprintf(path, sizeof path, "%s%s", folder, chips[lane]) >= sizeof path) { free(rom); return NULL; }
        uint8_t *chip = read_file(path, ROM_SIZE / 4);
        if (!chip) { free(rom); return NULL; }
        for (uint32_t i = 0; i < ROM_SIZE / 8; i++) {
            rom[i * 8 + lane * 2] = chip[i * 2 + 1];
            rom[i * 8 + lane * 2 + 1] = chip[i * 2];
        }
        free(chip);
    }
    return rom;
}

static uint8_t *find_rom(const char *folder, uint32_t sum, uint32_t size) {
    const mc_known_rom *known = mc_romdb_find(sum, size);
    const mc_rom_file *file = known ? mc_rom_index_rom(&roms, known) : NULL;
    uint8_t *rom = file ? read_file(file->path, size) : NULL;
    if (!rom && sum == ROM_RETAIL_SUM) rom = join_chips(folder);
    mc_rom_info info;
    if (rom && (!mc_rom_validate(rom, size, &info) || info.stored_checksum != sum)) {
        log_cb(RETRO_LOG_WARN, "[Livadix] ROM %08X is damaged\n", (unsigned)sum);
        free(rom);
        rom = NULL;
    }
    return rom;
}

static char folder[PATH_MAX_];     /* system/livadix/ */

static void choose_machine(const char *content);

static bool load_rom(void) {
    const char *system = NULL;
    environ_cb(RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY, &system);
    snprintf(folder, sizeof folder, "%s" SEP "livadix" SEP, system && *system ? system : ".");
    const char *folders[1] = {folder};
    if (!mc_rom_index_scan(&roms, folders, 1)) return false;
    if (option.automatic) { choose_machine(discs[disc_index]); read_options(); }
    const mc_known_rom *known = option.model ? mc_model_rom(option.model) : NULL;
    if (option.model) rom_image = known ? find_rom(folder, known->checksum, known->size) : NULL;
    else if (option.macintosh)
        rom_image = option.quadra ? find_rom(folder, ROM_QUADRA_SUM, ROM_QUADRA_SIZE) :
                    find_rom(folder, option.g3 ? ROM_G3_SUM : ROM_MACINTOSH_SUM, ROM_SIZE);
    else if (option.rom != ROM_DEVELOPMENT) rom_image = find_rom(folder, ROM_RETAIL_SUM, ROM_SIZE);
    if (!rom_image && !option.macintosh && option.rom != ROM_RETAIL) rom_image = find_rom(folder, ROM_DEVELOPMENT_SUM, ROM_SIZE);
    rom_size = option.model ? (known ? known->size : 0) : option.quadra ? ROM_QUADRA_SIZE : ROM_SIZE;
    if (rom_image) {
        log_cb(RETRO_LOG_INFO, "[Livadix] ROM %02X%02X%02X%02X\n", rom_image[0], rom_image[1], rom_image[2], rom_image[3]);
        return true;
    }
    if (option.model) {
        char text[512];
        if (known)
            snprintf(text, sizeof text, "No %s ROM found: put it (%u KB, checksum %08X, %s) in system/livadix.", option.model->name,
                     (unsigned)(known->size / 1024), (unsigned)known->checksum, known->file);
        else snprintf(text, sizeof text, "No %s ROM is known.", option.model->name);
        message(text);
        return false;
    }
    message(option.g3 ? "No Power Macintosh G3 ROM found: put it (4 MB, checksum 78F57389) in system/livadix." :
            option.quadra ? "No Quadra 605 ROM found: put it (1 MB, checksum FF7439EE) in system/livadix." : option.macintosh ? "No Power Macintosh 6100 ROM found: put it (4 MB, checksum 9FEB69B3) in system/livadix." :
            "No Pippin ROM found: put pippin.rom (Kinka 1.0) or pippin-dev.rom in system/livadix. Kinka 1.2 and 1.3 are not supported.");
    return false;
}

/* --- the discs ------------------------------------------------------------------ */

static bool has_extension(const char *path, const char *extension) {
    const char *dot = strrchr(path, '.');
    if (!dot) return false;
    for (dot++; *dot && *extension; dot++, extension++)
        if (tolower((unsigned char)*dot) != *extension) return false;
    return !*dot && !*extension;
}

static const char *file_name(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') name = p + 1;
    return name;
}

static void read_playlist(const char *path) {
    FILE *f = mc_file_open(path, "r");
    char line[PATH_MAX_];
    if (!f) return;
    while (disc_count < MAX_DISCS && fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && isspace((unsigned char)line[n - 1])) line[--n] = 0;
        if (!n || line[0] == '#') continue;
        const bool absolute = line[0] == '/' || line[0] == '\\' || (isalpha((unsigned char)line[0]) && line[1] == ':') || mc_path_is_uri(line);
        const int folder = absolute ? 0 : (int)(file_name(path) - path);
        if ((size_t)folder + n >= PATH_MAX_) continue;
        memcpy(discs[disc_count], path, (size_t)folder);
        memcpy(discs[disc_count] + folder, line, n + 1);
        disc_count++;
    }
    fclose(f);
}

/* A floppy image by its name: raw or DiskCopy 4.2 (mc_disk_floppy checks
 * its size). Everything else goes into the CD-ROM drive. */
static bool floppy_name(const char *path) {
    static const char *const extensions[] = {"dsk", "image", "img", "dc42", "diskcopy", "ima", NULL};
    for (size_t i = 0; extensions[i]; i++)
        if (has_extension(path, extensions[i])) return true;
    return false;
}

/* Where the medium in the drive is: a floppy drive or the CD-ROM drive. */
static mc_media_kind inside_kind = MC_MEDIA_CDROM;

static bool insert_disc(unsigned index) {
    char error[512] = "", sheet[PATH_MAX_], text[PATH_MAX_ + 600];
    if (!machine || index >= disc_count || !discs[index][0]) return true;   /* an empty tray */
    if (floppy_name(discs[index])) {
        mc_disk *floppy = mc_disk_open(discs[index], 0, 512, error, sizeof error);
        if (floppy && mc_disk_floppy(floppy)) {
            if (mc_machine_insert(machine, MC_MEDIA_FLOPPY, 0, floppy, error, sizeof error)) {
                disc_inside = (int)index;
                inside_kind = MC_MEDIA_FLOPPY;
                return true;
            }
            mc_disk_close(floppy);
            snprintf(text, sizeof text, "%s: %s", file_name(discs[index]), error);
            message(text);
            return false;
        }
        if (floppy) mc_disk_close(floppy);
        error[0] = 0;
    }
    const char *path = mc_disk_cue_sheet(discs[index], sheet, sizeof sheet);
    mc_disk *disk = mc_disk_open(path, 0, 2048, error, sizeof error);
    if (disk && mc_machine_insert(machine, MC_MEDIA_CDROM, 0, disk, error, sizeof error)) {
        disc_inside = (int)index;
        inside_kind = MC_MEDIA_CDROM;
        return true;
    }
    if (disk) mc_disk_close(disk);
    snprintf(text, sizeof text, "%s: %s", file_name(path), error);
    message(text);
    return false;
}

static bool set_eject_state(bool ejected) {
    if (ejected == tray_open) return true;
    if (ejected) {
        if (machine) mc_machine_eject(machine, inside_kind, 0);
        tray_open = true;
        return true;
    }
    if (!insert_disc(disc_index)) return false;
    tray_open = false;
    return true;
}
static bool get_eject_state(void) { return tray_open; }
static unsigned get_image_index(void) { return disc_index; }
static bool set_image_index(unsigned index) {
    if (!tray_open) return false;
    disc_index = index > disc_count ? disc_count : index;
    return true;
}
static unsigned get_num_images(void) { return disc_count; }
static bool replace_image_index(unsigned index, const struct retro_game_info *info) {
    if (index >= disc_count) return false;
    if (info && info->path) {
        snprintf(discs[index], PATH_MAX_, "%s", info->path);
        return true;
    }
    memmove(discs[index], discs[index + 1], (disc_count - index - 1) * sizeof discs[0]);
    disc_count--;
    if (disc_index > index) disc_index--;
    if (disc_inside == (int)index) disc_inside = -1;
    else if (disc_inside > (int)index) disc_inside--;
    return true;
}
static bool add_image_index(void) {
    if (disc_count >= MAX_DISCS) return false;
    discs[disc_count++][0] = 0;
    return true;
}
static bool set_initial_image(unsigned index, const char *path) {
    (void)path;
    disc_index = index;   /* checked once the content is loaded */
    return true;
}
static bool get_image_path(unsigned index, char *path, size_t length) {
    if (index >= disc_count) return false;
    snprintf(path, length, "%s", discs[index]);
    return true;
}
static bool get_image_label(unsigned index, char *label, size_t length) {
    if (index >= disc_count) return false;
    snprintf(label, length, "%s", file_name(discs[index]));
    char *dot = strrchr(label, '.');
    if (dot) *dot = 0;
    return true;
}

/* --- the machine ---------------------------------------------------------------- */

static int64_t mac_time(void) {
    /* The host's local time in seconds since 1 January 1904. */
    const time_t now = time(NULL);
    struct tm local = *localtime(&now);
    int y = local.tm_year + 1900;
    const int m = local.tm_mon + 1;
    y -= m <= 2;
    const int64_t era = y / 400, yoe = y - era * 400;
    const int64_t doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + local.tm_mday - 1;
    const int64_t days = era * 146097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719468;   /* since 1970 */
    return (days + 24107) * 86400 + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec;
}

static void set_save_path(const char *content) {
    const char *saves = NULL;
    const char *name = file_name(content);
    const char *dot = strrchr(name, '.');
    environ_cb(RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY, &saves);
    /* The board reads this file when it is built and writes it when it is closed. */
    config.nvram_private = 1;
    if (option.model) {         /* per model: its PRAM is not another's */
        snprintf(config.nvram, sizeof config.nvram, "%s" SEP "livadix-%s.nvram", saves && *saves ? saves : ".", option.model->key);
        return;
    }
    if (option.macintosh) {     /* its settings go with the one hard disk */
        snprintf(config.nvram, sizeof config.nvram, "%s" SEP "%s.nvram", saves && *saves ? saves : ".",
                 option.g3 ? "livadix-macintosh-g3" : option.quadra ? "livadix-macintosh-quadra" : "livadix-macintosh");
        return;
    }
    snprintf(config.nvram, sizeof config.nvram, "%s" SEP "%.*s.nvram", saves && *saves ? saves : ".",
             dot ? (int)(dot - name) : (int)strlen(name), name);
}

/* The Macintosh's start-up disk, written as the System writes it. Without
 * one it starts from a CD that holds a System. */
static FILE *open_hard_disk(const char *name, char *path, size_t capacity);
static bool unpack_failed;      /* open_hard_disk said why it has no disk */

static bool insert_hard_disk(void) {
    char own[96];
    const char *name = option.g3 ? "macintosh-g3.img" : "macintosh.img";
    char path[PATH_MAX_], error[512] = "", text[PATH_MAX_ + 600];
    FILE *f = NULL;
    unpack_failed = false;
    if (!mc_machine_drives(machine, MC_MEDIA_DISK)) return true;    /* the 128K and 512K have no SCSI port */
    if (option.model) {     /* its own disk, else the shared one */
        snprintf(own, sizeof own, "%s.img", option.model->key);
        f = open_hard_disk(own, path, sizeof path);
        if (f) name = own;
    }
    if (!f) f = open_hard_disk(name, path, sizeof path);
    if (!f && unpack_failed) return true;   /* it goes on without, as without a disk */
    if (!f && option.model) {
        snprintf(text, sizeof text, "No hard disk: put an image with a System as %s or macintosh.img in system/livadix. "
                 "Only start-up floppies and CDs work without it.", own);
        message(text);
        return true;
    }
    if (f) {
        fclose(f);
        mc_disk *disk = mc_disk_open(path, 1, 512, error, sizeof error);
        if (disk && mc_machine_insert(machine, MC_MEDIA_DISK, 0, disk, error, sizeof error)) return true;
        if (disk) mc_disk_close(disk);
        snprintf(text, sizeof text, "%s: %s", name, error);
        message(text);
        return false;
    }
    snprintf(text, sizeof text, "No hard disk: put an image with a System as %s in system/livadix. Only start-up CDs work without it.", name);
    message(text);
    return true;
}

/* NAME in system/livadix, opened for reading; a disk in MAME's format (its
 * mac_hdd list) beside it as NAME without .img plus .chd is unpacked into it
 * first, once. NULL when neither is there or the unpacking failed (said). */
static FILE *open_hard_disk(const char *name, char *path, size_t capacity) {
    char text[PATH_MAX_ + 600];
    snprintf(path, capacity, "%s%s", folder, name);
    FILE *f = fopen(path, "rb");
    if (!f) {       /* a disk in MAME's format (its mac_hdd list) is unpacked, once */
        char chd[PATH_MAX_ + 8];
        snprintf(chd, sizeof chd, "%.*s.chd", (int)(strlen(path) - 4), path);
        FILE *packed = fopen(chd, "rb");
        if (packed) {
            fclose(packed);
            log_cb(RETRO_LOG_INFO, "[Livadix] Unpacking %s\n", chd);
            const char *problem = mc_chd_unpack_disk(chd, path);
            if (problem) {
                snprintf(text, sizeof text, "%s: %s", file_name(chd), problem);
                message(text);
                unpack_failed = true;
                return NULL;
            }
            f = fopen(path, "rb");
        }
    }
    return f;
}

/* Macintosh (Automatic): the machine for the disc. A Mac OS Extended
 * volume needs Mac OS 8.1 (the G3's disk). Then the disc's own programs
 * (installers and utilities apart, mc_volume_programs): mostly
 * PowerPC-only ones need a Power Macintosh (the 6100, which runs 68k
 * programs too), 68k or fat ones go to the Quadra 605, the fastest for 68k
 * programs. A disc with only installers goes by what it holds for PowerPC
 * only (QuickDraw 3D, the Game Sprockets...), else by its date: from 1997
 * on the 6100. A machine whose ROM (or the G3's disk) is missing gives way
 * to the 6100. */
#define MAC_1997 2934921600u    /* 1 January 1997, in seconds since 1904 */
static bool have_file(const char *name) {
    char path[PATH_MAX_];
    snprintf(path, sizeof path, "%s%s", folder, name);
    FILE *f = fopen(path, "rb");
    if (f) fclose(f);
    return f != NULL;
}
static bool have_rom(uint32_t sum, uint32_t size) {
    const mc_known_rom *known = mc_romdb_find(sum, size);
    return known && mc_rom_index_rom(&roms, known);
}
static void choose_machine(const char *content) {
    char sheet[PATH_MAX_], error[256] = "", text[384];
    mc_volume_info info;
    mc_volume_code code;
    const char *path = mc_disk_cue_sheet(content, sheet, sizeof sheet);
    const char *pick = "macintosh_quadra";
    if (mc_volume_programs(path, &info, &code, error, sizeof error)) {
        if (info.kind == MC_IMAGE_HFS_PLUS) pick = "macintosh_g3";
        else if (code.ppc > code.m68k) pick = "macintosh";
        else if (!code.m68k && !code.fat && (code.ppc_hints || code.created >= MAC_1997)) pick = "macintosh";
    } else
        memset(&code, 0, sizeof code);
    if (!strcmp(pick, "macintosh_g3") && (!have_rom(ROM_G3_SUM, ROM_SIZE) || (!have_file("macintosh-g3.img") && !have_file("macintosh-g3.chd"))))
        pick = "macintosh";
    if (!strcmp(pick, "macintosh_quadra") && !have_rom(ROM_QUADRA_SUM, ROM_QUADRA_SIZE)) pick = "macintosh";
    auto_machine = pick;
    snprintf(text, sizeof text, "%s (%s; applications: %u 68k, %u PowerPC, %u both, %u installers or utilities; %u PowerPC-only files)",
             !strcmp(pick, "macintosh_g3") ? "Power Macintosh G3" : !strcmp(pick, "macintosh") ? "Power Macintosh 6100" : "Quadra 605",
             info.kind == MC_IMAGE_HFS_PLUS ? "Mac OS Extended" : mc_image_kind_name(info.kind), code.m68k, code.ppc, code.fat,
             code.helpers, code.ppc_hints);
    log_cb(RETRO_LOG_INFO, "[Livadix] Macintosh (Automatic): %s\n", text);
}

static bool start(void) {
    char error[1024] = "";
    machine = mc_machine_create(&config, rom_image, rom_size, error, sizeof error);
    if (!machine) { message(error); return false; }
    mc_machine_set_clock(machine, mac_time());
    deadline = mc_machine_time(machine);
    tray_open = false;
    disc_inside = -1;
    inside_kind = MC_MEDIA_CDROM;
    if (option.macintosh && !insert_hard_disk()) return false;
    return insert_disc(disc_index);
}

/* The System shuts itself down, so that it leaves its hard disk in order.
 * It gets a minute of its own time; a program that takes no power key or
 * asks something ends the wait. */
static void shut_down(void) {
    static int16_t dropped[2048 * 2];
    mc_shutdown sd;
    memset(&sd, 0, sizeof sd);
    if (!mc_shutdown_begin(&sd, machine)) return;
    const uint64_t end = mc_machine_time(machine) + 60ull * MC_C15M_HZ, cycles = mc_machine_rate(machine) / FPS + 1;
    while (mc_machine_time(machine) < end) {
        if (mc_machine_run(machine, cycles, mc_machine_time(machine) + FRAME_TIME) != MC_RUN_OK) return;
        while (mc_machine_audio_pull(machine, dropped, 2048) == 2048) {}
        mc_shutdown_step(&sd, machine);
        if (mc_shutdown_unanswered(&sd) || mc_shutdown_final(&sd, machine)) break;
    }
    if (mc_machine_time(machine) >= end || mc_shutdown_unanswered(&sd))
        log_cb(RETRO_LOG_WARN, "[Livadix] The System was not shut down\n");
}

static void stop(void) {
    char error[1024] = "";
    if (machine && option.macintosh && !powered_off) shut_down();
    powered_off = false;
    if (machine && !mc_machine_close(machine, error, sizeof error)) message(error);
    machine = NULL;
}

/* --- input ---------------------------------------------------------------------- */

/* The Applejack's switches as the machine takes them: Extended Keyboard
 * codes (src/hw/ppc/machines/pippin.c, applejack_switch). */
static const struct { unsigned id; uint8_t code; } pad[] = {
    {RETRO_DEVICE_ID_JOYPAD_UP, 0x3E}, {RETRO_DEVICE_ID_JOYPAD_DOWN, 0x3D},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, 0x3B}, {RETRO_DEVICE_ID_JOYPAD_RIGHT, 0x3C},
    {RETRO_DEVICE_ID_JOYPAD_A, 0x7A}, {RETRO_DEVICE_ID_JOYPAD_B, 0x78},
    {RETRO_DEVICE_ID_JOYPAD_X, 0x63}, {RETRO_DEVICE_ID_JOYPAD_Y, 0x76},
    {RETRO_DEVICE_ID_JOYPAD_SELECT, 0x60}, {RETRO_DEVICE_ID_JOYPAD_L2, 0x61}, {RETRO_DEVICE_ID_JOYPAD_START, 0x62},
    {RETRO_DEVICE_ID_JOYPAD_R, 0x64},
};
/* The Macintosh's keys on the same buttons: the arrows, Return, Escape,
 * Command, Space, Tab, Option, Return and Control. */
static const uint8_t mac_codes[sizeof pad / sizeof *pad] = {0x3E, 0x3D, 0x3B, 0x3C, 0x24, 0x35, 0x37, 0x31, 0x30, 0x3A, 0x4C, 0x36};
#define RIGHT_FIRE (sizeof pad / sizeof *pad - 1)
static bool pad_down[sizeof pad / sizeof *pad];
static int left_fire, rest_x, rest_y;

static const struct { uint16_t key; uint8_t code; } keys[] = {
    {RETROK_a, 0x00}, {RETROK_s, 0x01}, {RETROK_d, 0x02}, {RETROK_f, 0x03}, {RETROK_h, 0x04}, {RETROK_g, 0x05}, {RETROK_z, 0x06},
    {RETROK_x, 0x07}, {RETROK_c, 0x08}, {RETROK_v, 0x09}, {RETROK_OEM_102, 0x0A}, {RETROK_b, 0x0B}, {RETROK_q, 0x0C},
    {RETROK_w, 0x0D}, {RETROK_e, 0x0E}, {RETROK_r, 0x0F}, {RETROK_y, 0x10}, {RETROK_t, 0x11}, {RETROK_1, 0x12}, {RETROK_2, 0x13},
    {RETROK_3, 0x14}, {RETROK_4, 0x15}, {RETROK_6, 0x16}, {RETROK_5, 0x17}, {RETROK_EQUALS, 0x18}, {RETROK_9, 0x19},
    {RETROK_7, 0x1A}, {RETROK_MINUS, 0x1B}, {RETROK_8, 0x1C}, {RETROK_0, 0x1D}, {RETROK_RIGHTBRACKET, 0x1E}, {RETROK_o, 0x1F},
    {RETROK_u, 0x20}, {RETROK_LEFTBRACKET, 0x21}, {RETROK_i, 0x22}, {RETROK_p, 0x23}, {RETROK_RETURN, 0x24}, {RETROK_l, 0x25},
    {RETROK_j, 0x26}, {RETROK_QUOTE, 0x27}, {RETROK_k, 0x28}, {RETROK_SEMICOLON, 0x29}, {RETROK_BACKSLASH, 0x2A},
    {RETROK_COMMA, 0x2B}, {RETROK_SLASH, 0x2C}, {RETROK_n, 0x2D}, {RETROK_m, 0x2E}, {RETROK_PERIOD, 0x2F}, {RETROK_TAB, 0x30},
    {RETROK_SPACE, 0x31}, {RETROK_BACKQUOTE, 0x32}, {RETROK_BACKSPACE, 0x33}, {RETROK_ESCAPE, 0x35}, {RETROK_LCTRL, 0x36},
    {RETROK_LALT, 0x37}, {RETROK_LSHIFT, 0x38}, {RETROK_CAPSLOCK, 0x39}, {RETROK_LEFT, 0x3B}, {RETROK_RIGHT, 0x3C},
    {RETROK_DOWN, 0x3D}, {RETROK_UP, 0x3E}, {RETROK_KP_PERIOD, 0x41}, {RETROK_KP_MULTIPLY, 0x43}, {RETROK_KP_PLUS, 0x45},
    {RETROK_NUMLOCK, 0x47}, {RETROK_KP_DIVIDE, 0x4B}, {RETROK_KP_ENTER, 0x4C}, {RETROK_KP_MINUS, 0x4E}, {RETROK_KP_EQUALS, 0x51},
    {RETROK_KP0, 0x52}, {RETROK_KP1, 0x53}, {RETROK_KP2, 0x54}, {RETROK_KP3, 0x55}, {RETROK_KP4, 0x56}, {RETROK_KP5, 0x57},
    {RETROK_KP6, 0x58}, {RETROK_KP7, 0x59}, {RETROK_KP8, 0x5B}, {RETROK_KP9, 0x5C}, {RETROK_F5, 0x60}, {RETROK_F6, 0x61},
    {RETROK_F7, 0x62}, {RETROK_F3, 0x63}, {RETROK_F8, 0x64}, {RETROK_F9, 0x65}, {RETROK_F11, 0x67}, {RETROK_F10, 0x6D},
    {RETROK_F12, 0x6F}, {RETROK_INSERT, 0x72}, {RETROK_HOME, 0x73}, {RETROK_PAGEUP, 0x74}, {RETROK_DELETE, 0x75},
    {RETROK_F4, 0x76}, {RETROK_END, 0x77}, {RETROK_F2, 0x78}, {RETROK_PAGEDOWN, 0x79}, {RETROK_F1, 0x7A}, {RETROK_RSHIFT, 0x7B},
    {RETROK_RALT, 0x7C}, {RETROK_RCTRL, 0x7D},
};

static void RETRO_CALLCONV keyboard_event(bool down, unsigned keycode, uint32_t character, uint16_t modifiers) {
    (void)character;
    (void)modifiers;
    if (!machine) return;
    for (size_t i = 0; i < sizeof keys / sizeof *keys; i++)
        if (keys[i].key == keycode) { mc_machine_key(machine, keys[i].code, down); return; }
}

static void read_input(void) {
    input_poll_cb();
    for (size_t i = 0; i < sizeof pad / sizeof *pad; i++) {
        bool down = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, pad[i].id) != 0;
        if (i == RIGHT_FIRE) down |= input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT) != 0;
        if (down != pad_down[i]) mc_machine_key(machine, option.macintosh ? mac_codes[i] : pad[i].code, down);
        pad_down[i] = down;
    }
    const int fire = input_state_cb(0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L) ||
                     input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT);
    int dx = input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X);
    int dy = input_state_cb(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y);
    /* The stick: up to 12 counts a frame at full deflection, in 1/3276800
     * of a count so that small deflections add up. */
    const int x = input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X);
    const int y = input_state_cb(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);
    rest_x = x > 5000 || x < -5000 ? rest_x + x * 12 * (int)option.trackball : 0;
    rest_y = y > 5000 || y < -5000 ? rest_y + y * 12 * (int)option.trackball : 0;
    dx += rest_x / 3276800;
    dy += rest_y / 3276800;
    rest_x %= 3276800;
    rest_y %= 3276800;
    if (dx || dy || fire != left_fire) mc_machine_mouse(machine, dx, dy, fire);
    left_fire = fire;
}

/* --- sound ---------------------------------------------------------------------- */

static uint32_t sound_rate, sound_phase;
static int16_t sound_last[2];

static void send_audio(const int16_t *stereo, size_t frames) {
    while (frames) {
        const size_t n = audio_batch_cb(stereo, frames);
        if (!n || n > frames) return;
        stereo += 2 * n;
        frames -= n;
    }
}

/* The codec's rate follows the program (22050 or 44100 Hz, mostly); the
 * frontend gets one rate, so the samples are interpolated to it. */
static void run_audio(void) {
    int16_t in[1024 * 2], out[1024 * 2];
    const uint32_t rate = mc_machine_audio_rate(machine);
    size_t got, sent = 0, n = 0;
    if (rate != sound_rate) { sound_rate = rate; sound_phase = 0; }
    while (rate && (got = mc_machine_audio_pull(machine, in, 1024)) > 0) {
        for (size_t i = 0; i < got; i++) {
            while (sound_phase < OUT_RATE) {
                for (unsigned c = 0; c < 2; c++)
                    out[2 * n + c] = (int16_t)(sound_last[c] + ((int64_t)in[2 * i + c] - sound_last[c]) * sound_phase / OUT_RATE);
                sound_phase += rate;
                if (++n == 1024) { send_audio(out, n); sent += n; n = 0; }
            }
            sound_phase -= OUT_RATE;
            sound_last[0] = in[2 * i];
            sound_last[1] = in[2 * i + 1];
        }
        if (got < 1024) break;
    }
    if (n) send_audio(out, n);
    if (sent + n == 0) {   /* the codec is off: silence keeps the frontend's pace */
        memset(out, 0, sizeof out);
        send_audio(out, OUT_RATE / FPS);
    }
}

/* --- the libretro API ----------------------------------------------------------- */

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_set_environment(retro_environment_t cb) {
    environ_cb = cb;
    struct retro_log_callback log;
    log_cb = cb(RETRO_ENVIRONMENT_GET_LOG_INTERFACE, &log) ? log.log : fallback_log;
    livadix_vfs_init(cb);
    set_options();
}
RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }

RETRO_API void retro_init(void) {
    static struct retro_disk_control_callback basic = {
        set_eject_state, get_eject_state, get_image_index, set_image_index, get_num_images, replace_image_index, add_image_index};
    static struct retro_disk_control_ext_callback extended = {
        set_eject_state, get_eject_state, get_image_index, set_image_index, get_num_images, replace_image_index, add_image_index,
        set_initial_image, get_image_path, get_image_label};
    unsigned version = 0;
    if (environ_cb(RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION, &version) && version >= 1)
        environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE, &extended);
    else environ_cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, &basic);
}
RETRO_API void retro_deinit(void) {}

RETRO_API void retro_get_system_info(struct retro_system_info *info) {
    memset(info, 0, sizeof *info);
    info->library_name = "Livadix";
    info->library_version = CORE_VERSION;
    info->valid_extensions = "cue|chd|bin|iso|toast|cdr|m3u|dsk|image|img|dc42|diskcopy|ima";
    info->need_fullpath = true;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info) {
    memset(info, 0, sizeof *info);
    info->geometry.base_width = picture_w;
    info->geometry.base_height = picture_h;
    info->geometry.max_width = 2048;
    info->geometry.max_height = 2048;
    info->geometry.aspect_ratio = (float)picture_w / (float)picture_h;   /* square pixels: 512x342 on a compact Mac */
    info->timing.fps = FPS;
    info->timing.sample_rate = OUT_RATE;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game) {
    static const struct retro_input_descriptor descriptors[] = {
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_UP, "D-Pad Up"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_DOWN, "D-Pad Down"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_LEFT, "D-Pad Left"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_RIGHT, "D-Pad Right"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_A, "Green"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_B, "Red"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_X, "Blue"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_Y, "Yellow"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L, "Left Fire (Click)"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_R, "Right Fire"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_SELECT, "Square"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_L2, "Circle"},
        {0, RETRO_DEVICE_JOYPAD, 0, RETRO_DEVICE_ID_JOYPAD_START, "Diamond"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_X, "Trackball X"},
        {0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y, "Trackball Y"},
        {0, 0, 0, 0, NULL},
    };
    static const char *const mac_names[] = {
        "Up", "Down", "Left", "Right", "Return", "Escape", "Command", "Space", "Mouse Button", "Control", "Tab", "Option", "Enter",
        "Mouse X", "Mouse Y"};
    static struct retro_input_descriptor mac_descriptors[sizeof descriptors / sizeof *descriptors];
    enum retro_pixel_format format = RETRO_PIXEL_FORMAT_XRGB8888;
    struct retro_keyboard_callback keyboard = {keyboard_event};
    char yaml[512], error[1024] = "";
    if (!game || !game->path) return false;
    if (!environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &format)) return false;
    environ_cb(RETRO_ENVIRONMENT_SET_KEYBOARD_CALLBACK, &keyboard);
    read_options();
    memcpy(mac_descriptors, descriptors, sizeof descriptors);
    for (size_t i = 0; i < sizeof mac_names / sizeof *mac_names; i++) mac_descriptors[i].description = mac_names[i];
    environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, option.macintosh ? (void *)mac_descriptors : (void *)descriptors);

    const unsigned wanted = disc_index;
    disc_count = 0;
    if (has_extension(game->path, "m3u")) read_playlist(game->path);
    else snprintf(discs[disc_count++], PATH_MAX_, "%s", game->path);
    disc_index = wanted < disc_count ? wanted : 0;
    if (!disc_count) { message("The playlist names no disc"); return false; }

    if (!load_rom()) { retro_unload_game(); return false; }
    const bool development = rom_image[0] == 0x2B && rom_image[1] == 0xF6;
    const bool ppc = option.model && mc_model_ppc(option.model);
    char ram[32] = "";
    if (option.model && option.mac_ram_mb) snprintf(ram, sizeof ram, ", ram_mb: %u", option.mac_ram_mb);
    const int n = option.model ?
        snprintf(yaml, sizeof yaml, "model: %s\nemulation: {startup_sound: %s%s%s%s%s%s}\nsound: {floppy: false}\n", option.model->key,
                 option.startup_sound ? "true" : "false", ram, ppc ? ", jit: " : "", ppc ? (option.jit ? "true" : "false") : "",
                 ppc ? ", m68k_accelerator: " : "", ppc ? (option.mac_accelerator ? "true" : "false") : "") :
        option.g3 ?
        snprintf(yaml, sizeof yaml, "model: power-macintosh-g3\nemulation: {ram_mb: %u, jit: %s, startup_sound: %s, m68k_accelerator: %s, "
                 "cpu_mhz: %u}\nvideo: {resolution: 800x600, depth: 16}\nsound: {floppy: false}\n", option.mac_ram_mb,
                 option.jit ? "true" : "false", option.startup_sound ? "true" : "false", option.mac_accelerator ? "true" : "false",
                 option.mac_mhz) :
        option.quadra ?
        snprintf(yaml, sizeof yaml, "model: quadra-605\nemulation: {ram_mb: %u, startup_sound: %s, cpu_mhz: %u}\n"
                 "video: {resolution: 640x480}\nsound: {floppy: false}\n", option.mac_ram_mb, option.startup_sound ? "true" : "false",
                 option.mac_mhz) :
        option.macintosh ?
        snprintf(yaml, sizeof yaml, "model: power-macintosh-6100\nemulation: {ram_mb: %u, jit: %s, startup_sound: %s, m68k_accelerator: %s, "
                 "cpu_mhz: %u}\nsound: {floppy: false}\n", option.mac_ram_mb, option.jit ? "true" : "false",
                 option.startup_sound ? "true" : "false", option.mac_accelerator ? "true" : "false", option.mac_mhz) :
        snprintf(yaml, sizeof yaml, "model: %s\nemulation: {ram_mb: %u, jit: %s, startup_sound: %s}\nsound: {floppy: false}\n",
                           development ? "pippin-dev" : "pippin", option.ram_mb, option.jit ? "true" : "false",
                           option.startup_sound ? "true" : "false");
    if (!mc_config_parse(yaml, (size_t)n, "livadix.yaml", NULL, &config, error, sizeof error)) {
        message(error);
        retro_unload_game();
        return false;
    }
    config.roms = &roms;
    if (option.g3) {     /* its hard disk and its CD-ROM drive are on the ATA buses */
        config.disk_count = 1;
        config.disks[0].bus = config.cdrom_bus = MC_BUS_ATA;
    }
    if (option.model) {  /* the internal IDE disk and the bay's ATAPI CD-ROM drive of the models that have them */
        const unsigned features = mc_machine_features(option.model);
        if (features & MC_FEATURE_ATA_DISK) {
            config.disk_count = 1;
            config.disks[0].bus = MC_BUS_ATA;
        }
        /* a CD-ROM drive in the media bay takes the floppy drive's place: not for a floppy */
        if ((features & MC_FEATURE_ATA_CD) && !((features & MC_FEATURE_MEDIA_BAY) && floppy_name(discs[disc_index])))
            config.cdrom_bus = MC_BUS_ATA;
    }
    set_save_path(game->path);
    if (!start()) { retro_unload_game(); return false; }
    uint64_t quirks = RETRO_SERIALIZATION_QUIRK_ENDIAN_DEPENDENT | RETRO_SERIALIZATION_QUIRK_PLATFORM_DEPENDENT;
    environ_cb(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS, &quirks);
    return true;
}
RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t count) {
    (void)type; (void)info; (void)count;
    return false;
}

RETRO_API void retro_unload_game(void) {
    stop();
    mc_rom_index_free(&roms);
    memset(&roms, 0, sizeof roms);
    free(rom_image);
    rom_image = NULL;
    free(picture);
    picture = NULL;
    picture_pixels = 0;
    picture_w = 640;
    picture_h = 480;
    disc_count = disc_index = 0;
    memset(pad_down, 0, sizeof pad_down);
    left_fire = rest_x = rest_y = 0;
}

RETRO_API void retro_reset(void) {
    stop();   /* writes the saved games, which the new machine reads */
    memset(pad_down, 0, sizeof pad_down);
    left_fire = 0;
    start();
}

RETRO_API void retro_run(void) {
    bool updated = false;
    mc_framebuffer fb;
    if (!machine) { video_cb(NULL, picture_w, picture_h, picture_w * 4); return; }
    if (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated) && updated) {
        const unsigned speed = (unsigned)atoi(get_option("livadix_trackball_speed", "100"));
        option.trackball = speed ? speed : 100;
    }
    read_input();

    deadline += FRAME_TIME;
    const uint64_t cycles = mc_machine_rate(machine) / FPS + 1;
    while (mc_machine_time(machine) < deadline) {
        const mc_run_status status = mc_machine_run(machine, cycles, deadline);
        if (status == MC_RUN_OK) continue;
        if (status == MC_RUN_ERROR) message(mc_machine_error(machine));
        powered_off = true;
        stop();
        environ_cb(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
        video_cb(NULL, picture_w, picture_h, picture_w * 4);
        return;
    }
    run_audio();

    if (mc_machine_framebuffer(machine, &fb) && fb.width && fb.height) {
        const size_t pixels = (size_t)fb.width * fb.height;
        if (pixels > picture_pixels) {
            uint32_t *larger = realloc(picture, pixels * 4);
            if (!larger) { video_cb(NULL, picture_w, picture_h, picture_w * 4); return; }
            picture = larger;
            picture_pixels = pixels;
        }
        if (fb.width != picture_w || fb.height != picture_h) {
            struct retro_system_av_info info;
            picture_w = fb.width;
            picture_h = fb.height;
            retro_get_system_av_info(&info);
            environ_cb(RETRO_ENVIRONMENT_SET_GEOMETRY, &info.geometry);
        }
        mc_framebuffer_argb(&fb, picture);
    } else if (!picture) {
        picture = calloc((size_t)picture_w * picture_h, 4);
        if (!picture) return;
        picture_pixels = (size_t)picture_w * picture_h;
    } else memset(picture, 0, (size_t)picture_w * picture_h * 4);
    video_cb(picture, picture_w, picture_h, picture_w * 4);
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) { (void)port; (void)device; }
RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

/* --- saved states: this layer's part, then the machine's (machine.h) --------------- */

typedef struct front_state {
    char magic[8];
    uint64_t deadline, disc_sectors;
    int32_t disc, disc_index, tray_open;
    int32_t left_fire, rest_x, rest_y;
    uint32_t sound_rate, sound_phase;
    int16_t sound_last[2];
    uint8_t pad_down[16];
    uint8_t reserved[4];
} front_state;
static const char front_magic[8] = "LIVADX1";

RETRO_API size_t retro_serialize_size(void) {
    const size_t size = mc_machine_state_size(machine);
    return size ? sizeof(front_state) + size : 0;
}
RETRO_API bool retro_serialize(void *data, size_t size) {
    front_state f;
    if (!machine || size < retro_serialize_size()) return false;
    memset(&f, 0, sizeof f);
    memcpy(f.magic, front_magic, sizeof f.magic);
    f.deadline = deadline;
    f.disc = disc_inside;
    f.disc_sectors = mc_disk_sectors(mc_machine_media(machine, MC_MEDIA_CDROM, 0, NULL));
    f.disc_index = (int32_t)disc_index;
    f.tray_open = tray_open;
    f.left_fire = left_fire;
    f.rest_x = rest_x;
    f.rest_y = rest_y;
    f.sound_rate = sound_rate;
    f.sound_phase = sound_phase;
    memcpy(f.sound_last, sound_last, sizeof f.sound_last);
    for (size_t i = 0; i < sizeof pad / sizeof *pad; i++) f.pad_down[i] = pad_down[i];
    memcpy(data, &f, sizeof f);
    return mc_machine_state_save(machine, (uint8_t *)data + sizeof f, size - sizeof f) != 0;
}
RETRO_API bool retro_unserialize(const void *data, size_t size) {
    front_state f;
    int disc = 0;
    if (!machine || size < retro_serialize_size()) return false;
    memcpy(&f, data, sizeof f);
    const uint8_t *state = (const uint8_t *)data + sizeof f;
    if (memcmp(f.magic, front_magic, sizeof f.magic) || !mc_machine_state_check(machine, state, size - sizeof f, &disc)) {
        log_cb(RETRO_LOG_ERROR, "[Livadix] This state is of another version of the core, another ROM or another memory size\n");
        return false;
    }
    if (disc) {
        /* The disc of the state goes back into the drive first. */
        if (f.disc < 0 || f.disc >= (int32_t)disc_count) return false;
        if (disc_inside != f.disc || !mc_machine_state_disc(machine)) {
            mc_machine_eject(machine, MC_MEDIA_CDROM, 0);
            if (!insert_disc((unsigned)f.disc) || !mc_machine_state_disc(machine)) return false;
        }
        if (mc_disk_sectors(mc_machine_media(machine, MC_MEDIA_CDROM, 0, NULL)) != f.disc_sectors) {
            log_cb(RETRO_LOG_ERROR, "[Livadix] This state is of another disc\n");
            return false;
        }
    }
    if (!mc_machine_state_load(machine, state, size - sizeof f)) return false;
    deadline = f.deadline;
    disc_index = f.disc_index >= 0 && f.disc_index <= (int32_t)disc_count ? (unsigned)f.disc_index : 0;
    tray_open = f.tray_open != 0;
    left_fire = f.left_fire;
    rest_x = f.rest_x;
    rest_y = f.rest_y;
    sound_rate = f.sound_rate;
    sound_phase = f.sound_phase;
    memcpy(sound_last, f.sound_last, sizeof sound_last);
    for (size_t i = 0; i < sizeof pad / sizeof *pad; i++) pad_down[i] = f.pad_down[i] != 0;
    return true;
}
RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code) { (void)index; (void)enabled; (void)code; }
RETRO_API void *retro_get_memory_data(unsigned id) { (void)id; return NULL; }
RETRO_API size_t retro_get_memory_size(unsigned id) { (void)id; return 0; }
