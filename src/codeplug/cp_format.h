/* Made by tools/codeplug/gen.py from schema.json. Do not edit. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#define CP_VERSION 1
#define CP_BASE    0x010000u
#define CP_SECTORS 64
#define CP_PAGES   46      /* of all tables */

enum { CP_MODE_NONE = 0, CP_MODE_NFM = 1, CP_MODE_FM = 2, CP_MODE_DMR = 3, CP_MODE_P25 = 5, CP_MODE_YSF = 6, CP_MODE_NXDN48 = 7, CP_MODE_NXDN96 = 8, CP_MODE_DSTAR = 9, CP_MODE_M17 = 10, CP_MODE_AM = 11, CP_MODE_USB = 12, CP_MODE_LSB = 13 };
enum { CP_STEP_DEFAULT = 0, CP_STEP_2_5 = 1, CP_STEP_5 = 2, CP_STEP_6_25 = 3, CP_STEP_10 = 4, CP_STEP_12_5 = 5, CP_STEP_20 = 6, CP_STEP_25 = 7, CP_STEP_50 = 8, CP_STEP_100 = 9, CP_STEP_0_01 = 10, CP_STEP_0_1 = 11, CP_STEP_1 = 12 };
enum { CP_CONTACT_KIND_EMPTY = 0, CP_CONTACT_KIND_GROUP = 1, CP_CONTACT_KIND_PRIVATE = 2, CP_CONTACT_KIND_ALL = 3, CP_CONTACT_KIND_CALLSIGN = 4 };
enum { CP_ADMIT_DEFAULT = 0, CP_ADMIT_ALWAYS = 1, CP_ADMIT_FREE = 2, CP_ADMIT_COLOUR = 3 };
enum { CP_PATH_DEFAULT = 0, CP_PATH_REPEATER = 1, CP_PATH_DIRECT = 2, CP_PATH_DIRECT_SLOTS = 3 };
enum { CP_YSF_WIDTH_DEFAULT = 0, CP_YSF_WIDTH_NARROW = 1, CP_YSF_WIDTH_WIDE = 2 };
enum { CP_REFLECTOR_KIND_EMPTY = 0, CP_REFLECTOR_KIND_DSTAR_REPEATER = 1, CP_REFLECTOR_KIND_DSTAR_REFLECTOR = 2, CP_REFLECTOR_KIND_YSF_REFLECTOR = 3, CP_REFLECTOR_KIND_M17_REFLECTOR = 4 };
enum { CP_BAND_EMPTY = 0, CP_BAND_FM = 1, CP_BAND_AM = 2, CP_BAND_USB = 3, CP_BAND_LSB = 4 };
enum { CP_OFF_ON_DEFAULT = 0, CP_OFF_ON_OFF = 1, CP_OFF_ON_ON = 2 };

/* A tone: its kind, and tenths of a Hz or the code as a number. */
#define CP_TONE_KIND  0xC000u
#define CP_TONE_CTCSS 0x4000u
#define CP_TONE_DCS_N 0x8000u
#define CP_TONE_DCS_I 0xC000u

enum { CP_CHANNEL_RX_ONLY = 1, CP_CHANNEL_SCAN_SKIP = 2, CP_CHANNEL_BUSY_LOCK = 4, CP_CHANNEL_VOX = 8 };
struct cp_channel {
    char name[24];
    uint32_t rx_hz;
    uint32_t tx_hz;
    uint8_t mode;   /* CP_MODE_ */
    uint8_t power;
    uint16_t flags;   /* the enum above */
    uint8_t step;   /* CP_STEP_ */
    uint8_t squelch;   /* 0: default, else + 1 */
    uint8_t tot_15s;
    uint8_t station;   /* station, from 1; 0: none */
    uint16_t rx_tone;
    uint16_t tx_tone;
    uint16_t contact;   /* contact, from 1; 0: none */
    uint8_t rx_group;   /* rx_group, from 1; 0: none */
    uint8_t scan_list;   /* scan_list, from 1; 0: none */
    union {
        struct {
            uint8_t tail;   /* CP_OFF_ON_ */
        } fm;
        struct {
            uint8_t colour;   /* 0: default, else + 1 */
            uint8_t slot;
            uint8_t admit;   /* CP_ADMIT_ */
            uint8_t path;   /* CP_PATH_ */
        } dmr;
        struct {
            uint16_t nac;   /* 0: default, else + 1 */
        } p25;
        struct {
            uint8_t dgid_rx;
            uint8_t dgid_tx;
            uint8_t width;   /* CP_YSF_WIDTH_ */
            uint8_t reflector;   /* reflector, from 1; 0: none */
        } ysf;
        struct {
            uint8_t ran;   /* 0: default, else + 1 */
        } nxdn;
        struct {
            uint8_t reflector;   /* reflector, from 1; 0: none */
            uint8_t path;   /* CP_PATH_ */
        } dstar;
        struct {
            uint8_t can;   /* 0: default, else + 1 */
            uint8_t reflector;   /* reflector, from 1; 0: none */
        } m17;
        uint8_t raw[12];
    } own;
    uint8_t spare[4];
};
_Static_assert(sizeof(struct cp_channel) == 64, "channel");
_Static_assert(offsetof(struct cp_channel, name) == 0, "channel.name");
_Static_assert(offsetof(struct cp_channel, rx_hz) == 24, "channel.rx_hz");
_Static_assert(offsetof(struct cp_channel, tx_hz) == 28, "channel.tx_hz");
_Static_assert(offsetof(struct cp_channel, mode) == 32, "channel.mode");
_Static_assert(offsetof(struct cp_channel, power) == 33, "channel.power");
_Static_assert(offsetof(struct cp_channel, flags) == 34, "channel.flags");
_Static_assert(offsetof(struct cp_channel, step) == 36, "channel.step");
_Static_assert(offsetof(struct cp_channel, squelch) == 37, "channel.squelch");
_Static_assert(offsetof(struct cp_channel, tot_15s) == 38, "channel.tot_15s");
_Static_assert(offsetof(struct cp_channel, station) == 39, "channel.station");
_Static_assert(offsetof(struct cp_channel, rx_tone) == 40, "channel.rx_tone");
_Static_assert(offsetof(struct cp_channel, tx_tone) == 42, "channel.tx_tone");
_Static_assert(offsetof(struct cp_channel, contact) == 44, "channel.contact");
_Static_assert(offsetof(struct cp_channel, rx_group) == 46, "channel.rx_group");
_Static_assert(offsetof(struct cp_channel, scan_list) == 47, "channel.scan_list");
_Static_assert(offsetof(struct cp_channel, own) == 48, "channel.own");
_Static_assert(offsetof(struct cp_channel, spare) == 60, "channel.spare");

struct cp_contact {
    char name[24];
    char call[12];
    uint32_t number;
    uint8_t kind;   /* CP_CONTACT_KIND_ */
    uint8_t slot;
    uint16_t modes;   /* 1 << CP_MODE_ */
    uint8_t spare[4];
};
_Static_assert(sizeof(struct cp_contact) == 48, "contact");
_Static_assert(offsetof(struct cp_contact, name) == 0, "contact.name");
_Static_assert(offsetof(struct cp_contact, call) == 24, "contact.call");
_Static_assert(offsetof(struct cp_contact, number) == 36, "contact.number");
_Static_assert(offsetof(struct cp_contact, kind) == 40, "contact.kind");
_Static_assert(offsetof(struct cp_contact, slot) == 41, "contact.slot");
_Static_assert(offsetof(struct cp_contact, modes) == 42, "contact.modes");
_Static_assert(offsetof(struct cp_contact, spare) == 44, "contact.spare");

struct cp_zone {
    char name[24];
    uint16_t channels[96];   /* channel, from 1; 0: none */
    uint8_t spare[8];
};
_Static_assert(sizeof(struct cp_zone) == 224, "zone");
_Static_assert(offsetof(struct cp_zone, name) == 0, "zone.name");
_Static_assert(offsetof(struct cp_zone, channels) == 24, "zone.channels");
_Static_assert(offsetof(struct cp_zone, spare) == 216, "zone.spare");

struct cp_rx_group {
    char name[24];
    uint16_t contacts[32];   /* contact, from 1; 0: none */
    uint8_t spare[8];
};
_Static_assert(sizeof(struct cp_rx_group) == 96, "rx_group");
_Static_assert(offsetof(struct cp_rx_group, name) == 0, "rx_group.name");
_Static_assert(offsetof(struct cp_rx_group, contacts) == 24, "rx_group.contacts");
_Static_assert(offsetof(struct cp_rx_group, spare) == 88, "rx_group.spare");

struct cp_scan_list {
    char name[24];
    uint16_t channels[32];   /* channel, from 1; 0: none */
    uint16_t priority;   /* channel, from 1; 0: none */
    uint8_t hold_100ms;
    uint8_t spare[5];
};
_Static_assert(sizeof(struct cp_scan_list) == 96, "scan_list");
_Static_assert(offsetof(struct cp_scan_list, name) == 0, "scan_list.name");
_Static_assert(offsetof(struct cp_scan_list, channels) == 24, "scan_list.channels");
_Static_assert(offsetof(struct cp_scan_list, priority) == 88, "scan_list.priority");
_Static_assert(offsetof(struct cp_scan_list, hold_100ms) == 90, "scan_list.hold_100ms");
_Static_assert(offsetof(struct cp_scan_list, spare) == 91, "scan_list.spare");

struct cp_station {
    char name[24];
    char call[12];
    uint32_t dmr_id;
    uint16_t nxdn_id;
    uint8_t ssid;
    uint8_t spare1[1];
    char suffix[4];
    uint8_t spare[16];
};
_Static_assert(sizeof(struct cp_station) == 64, "station");
_Static_assert(offsetof(struct cp_station, name) == 0, "station.name");
_Static_assert(offsetof(struct cp_station, call) == 24, "station.call");
_Static_assert(offsetof(struct cp_station, dmr_id) == 36, "station.dmr_id");
_Static_assert(offsetof(struct cp_station, nxdn_id) == 40, "station.nxdn_id");
_Static_assert(offsetof(struct cp_station, ssid) == 42, "station.ssid");
_Static_assert(offsetof(struct cp_station, spare1) == 43, "station.spare1");
_Static_assert(offsetof(struct cp_station, suffix) == 44, "station.suffix");
_Static_assert(offsetof(struct cp_station, spare) == 48, "station.spare");

struct cp_reflector {
    char name[24];
    char call[12];
    uint8_t kind;   /* CP_REFLECTOR_KIND_ */
    char module[1];
    uint8_t spare[10];
};
_Static_assert(sizeof(struct cp_reflector) == 48, "reflector");
_Static_assert(offsetof(struct cp_reflector, name) == 0, "reflector.name");
_Static_assert(offsetof(struct cp_reflector, call) == 24, "reflector.call");
_Static_assert(offsetof(struct cp_reflector, kind) == 36, "reflector.kind");
_Static_assert(offsetof(struct cp_reflector, module) == 37, "reflector.module");
_Static_assert(offsetof(struct cp_reflector, spare) == 38, "reflector.spare");

struct cp_aprs {
    char name[24];
    uint32_t hz;
    char path[24];
    char symbol[2];
    uint16_t interval_s;
    uint8_t station;   /* station, from 1; 0: none */
    uint8_t spare[7];
};
_Static_assert(sizeof(struct cp_aprs) == 64, "aprs");
_Static_assert(offsetof(struct cp_aprs, name) == 0, "aprs.name");
_Static_assert(offsetof(struct cp_aprs, hz) == 24, "aprs.hz");
_Static_assert(offsetof(struct cp_aprs, path) == 28, "aprs.path");
_Static_assert(offsetof(struct cp_aprs, symbol) == 52, "aprs.symbol");
_Static_assert(offsetof(struct cp_aprs, interval_s) == 54, "aprs.interval_s");
_Static_assert(offsetof(struct cp_aprs, station) == 56, "aprs.station");
_Static_assert(offsetof(struct cp_aprs, spare) == 57, "aprs.spare");

struct cp_broadcast {
    char name[24];
    uint32_t hz;
    uint8_t band;   /* CP_BAND_ */
    uint8_t spare[3];
};
_Static_assert(sizeof(struct cp_broadcast) == 32, "broadcast");
_Static_assert(offsetof(struct cp_broadcast, name) == 0, "broadcast.name");
_Static_assert(offsetof(struct cp_broadcast, hz) == 24, "broadcast.hz");
_Static_assert(offsetof(struct cp_broadcast, band) == 28, "broadcast.band");
_Static_assert(offsetof(struct cp_broadcast, spare) == 29, "broadcast.spare");

struct cp_message {
    char text[128];
};
_Static_assert(sizeof(struct cp_message) == 128, "message");
_Static_assert(offsetof(struct cp_message, text) == 0, "message.text");

enum cp_table { CP_CHANNEL = 1, CP_CONTACT = 2, CP_ZONE = 3, CP_RX_GROUP = 4, CP_SCAN_LIST = 5, CP_STATION = 6, CP_REFLECTOR = 7, CP_APRS = 8, CP_BROADCAST = 9, CP_MESSAGE = 10, CP_SETTINGS = 11 };
/* id, bytes, how many, a page, pages, the first of them among all */
#define CP_TABLES(X) \
    X(1, 64, 1000, 63, 16, 0) \
    X(2, 48, 1000, 85, 12, 16) \
    X(3, 224, 128, 18, 8, 28) \
    X(4, 96, 80, 42, 2, 36) \
    X(5, 96, 40, 42, 1, 38) \
    X(6, 64, 8, 63, 1, 39) \
    X(7, 48, 120, 85, 2, 40) \
    X(8, 64, 8, 63, 1, 42) \
    X(9, 32, 100, 127, 1, 43) \
    X(10, 128, 30, 31, 1, 44) \
    X(11, 0, 0, 0, 1, 45)

/* The settings' keys */
enum cp_key { CP_KEY_VOLUME = 1, CP_KEY_LIGHT_S = 2, CP_KEY_BRIGHTNESS = 3, CP_KEY_BEEP = 4, CP_KEY_LANGUAGE = 5, CP_KEY_SQUELCH = 6, CP_KEY_TOT_15S = 7, CP_KEY_POWER = 8, CP_KEY_STEP = 9, CP_KEY_STATION = 10, CP_KEY_VOX = 11, CP_KEY_MIC_GAIN = 12, CP_KEY_KEYS = 13, CP_KEY_COLOURS = 14, CP_KEY_APRS = 15, CP_KEY_MUTED = 16, CP_KEY_MOVED = 17, CP_KEY_WRITING = 18, CP_KEY_UTC_15MIN = 19, CP_KEY_GPS = 20, CP_KEY_PLACE = 21, CP_KEY_RADIO_HZ = 22, CP_KEY_RADIO_BANDS = 23 };
