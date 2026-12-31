/* BT-9000 / RT-950 Pro digital firmware. Copyright (C) 2026 Junqiang Shi, VA3BPF / BG8AM. */
/* What the screens say. English is here; the other languages are files in the SPI flash (languages/, tools/res.py), found by a
   text's name, so a file may be older or newer than the firmware: what it lacks is shown in English. */
#pragma once
#include <stdbool.h>
#define TEXTS(X) \
    X(MENU_SCAN, "Scan") \
    X(MENU_ZONE, "Zone") \
    X(MENU_CONTACT, "Contacts") \
    X(MENU_HEARD, "Heard") \
    X(MENU_SCOPE, "Scope") \
    X(MENU_TOOLS, "Tools") \
    X(MENU_EDIT, "Edit") \
    X(MENU_CHANNEL, "Store") \
    X(MENU_SOUND, "Sound") \
    X(MENU_SCREEN, "Display") \
    X(MENU_SELF, "Station") \
    X(MENU_ABOUT, "About") \
    X(MODE, "Mode") \
    X(TONE, "Tone") \
    X(SHIFT, "Shift") \
    X(SLOT, "TS") \
    X(CALL, "Call") \
    X(COLOUR, "CC") \
    X(POWER, "Power") \
    X(STEP, "Step") \
    X(SQUELCH, "Squelch") \
    X(NAME, "Name") \
    X(VOICE, "Voice") \
    X(OFF, "Off") \
    X(ON, "On") \
    X(NONE, "None") \
    X(ALL, "All") \
    X(ALL_SHORT, "all") \
    X(NO_POWER, "No TX") \
    X(OPEN, "Open") \
    X(NOW, "now") \
    X(MINUTES, "%lu min") \
    X(HOURS, "%lu h") \
    X(MUTE, "Mute") \
    X(BLUETOOTH, "BT") \
    X(RX, "RX") \
    X(TX, "TX") \
    X(LISTENING, "Receiving") \
    X(TALKING, "Talking") \
    X(SENDING, "Transmitting") \
    X(UNPOWERED, "No power") \
    X(LEFT, "%u:%02u left") \
    X(LONGEST, "max %u:%02u") \
    X(TG_ALL, "TG all") \
    X(PAUSED, "paused") \
    X(MENU, "Menu") \
    X(CHANNEL, "Channel") \
    X(KEY_MENU, "OK menu") \
    X(KEY_HOLD, "Hold: edit") \
    X(KEY_SCOPE, "> scope") \
    X(KEY_ARROWS, "Arrows: go") \
    X(KEY_CHANGE, "Knob: set") \
    X(KEY_EXIT, "Back: exit") \
    X(KEY_TURN, "Up/Dn: go") \
    X(KEY_MOVE, "Knob: move") \
    X(KEY_TUNE_TO, "OK: tune") \
    X(KEY_DONE, "OK: done") \
    X(KEY_DELETE, "Back: delete") \
    X(KEY_CHOOSE, "Up/Dn: go") \
    X(KEY_OPEN, "OK: open") \
    X(KEY_DIGITS, "0-9: go") \
    X(KEY_KNOB, "Knob: go") \
    X(KEY_USE, "OK: use") \
    X(KEY_ANSWER, "PTT: answer") \
    X(KEY_TUNE, "Knob: tune") \
    X(KEY_END, "PTT up: end") \
    X(STORE, "Store as") \
    X(DELETE, "Delete channel") \
    X(VOLUME, "Volume") \
    X(SPEAKER, "Speaker") \
    X(BRIGHTNESS, "Brightness") \
    X(LIGHT, "Light stays on") \
    X(LANGUAGE, "Language") \
    X(MY_CALL, "My callsign") \
    X(MY_ID, "DMR / P25 ID") \
    X(MY_NXDN, "NXDN ID") \
    X(VERSION, "Version") \
    X(BATTERY, "Battery") \
    X(IDS, "ID list") \
    X(AGAIN, "update %03u") \
    X(FULL, "Full") \
    X(SECONDS, "%d s") \
    X(ALWAYS, "Always") \
    X(ALL_CHANNELS, "All channels") \
    X(NO_CONTACTS, "No contacts") \
    X(IN_USE, "In use") \
    X(ALL_CALL, "All call") \
    X(OUT_OF_RANGE, "Out of range") \
    X(OUT_OF_BAND, "Not a ham band") \
    X(ZONE_EMPTY, "Zone is empty") \
    X(NO_CHANNELS, "No channels") \
    X(PRESS_VM, "V/M to tune") \
    X(WRONG_MODE, "Wrong mode") \
    X(NOT_STORED, "Not stored") \
    X(STORED, "Stored") \
    X(STORED_FULL, "Stored, zone full") \
    X(NOT_DELETED, "Not deleted") \
    X(DELETED, "Deleted") \
    X(NO_CALIBRATION, "No power data") \
    X(CANNOT_SEND, "Cannot send") \
    X(ENCRYPTED, "Encrypted") \
    X(WRITING, "Programming") \
    X(NOT_FINISHED, "Not finished") \
    X(LOADING, "Loading files") \
    X(MONITOR, "Monitor") \
    X(OPEN_PAGE, "Open") \
    X(TIME, "Time") \
    X(TIME_ZONE, "Time zone") \
    X(GPS_TIME, "Time by GPS") \
    X(NOT_SET, "Not set") \
    X(NO_CALL, "Set your callsign") \
    X(NO_ID, "Set your ID") \
    X(SEARCHING, "Searching") \
    X(FIXED, "Fixed") \
    X(SATELLITES, "%d in use") \
    X(SEEN, "%d in view") \
    X(GO_OUT, "Go outdoors") \
    X(LATITUDE, "Latitude") \
    X(LONGITUDE, "Longitude") \
    X(HEIGHT, "Altitude") \
    X(SPEED, "Speed") \
    X(COURSE, "Course") \
    X(PRECISION, "Precision") \
    X(SUNRISE, "Sunrise") \
    X(SUNSET, "Sunset") \
    X(FIX, "Fix") \
    X(SUNDAY, "Sun") \
    X(MONDAY, "Mon") \
    X(TUESDAY, "Tue") \
    X(WEDNESDAY, "Wed") \
    X(THURSDAY, "Thu") \
    X(FRIDAY, "Fri") \
    X(SATURDAY, "Sat") \
    X(TOOL_RADIO, "Radio") \
    X(TOOL_SATS, "Satellites") \
    X(KEY_PAGE, "OK: page") \
    X(KEY_SETTINGS, "Hold: set") \
    X(KEY_BAND, "V/M: band") \
    X(KEY_MODE, "Side 1: mode") \
    X(NO_PATCH, "No SSB patch") \
    X(FM_ALONE, "FM only") \
    X(KEY_SWEEP, "Side key 2: scan") \
    X(KEY_STORE, "*: store") \
    X(KEY_FORGET, "*: delete") \
    X(KEY_FREQ, "</>: freq") \
    X(KEY_BEACON, "PTT: beacon") \
    X(KEY_TALK, "PTT: talk") \
    X(STATIONS, "%d stored") \
    X(STATION_OF, "Station %d of %d") \
    X(STEREO, "Stereo") \
    X(BANDWIDTH, "BW") \
    X(GAIN, "Gain") \
    X(LOUDNESS, "Vol") \
    X(BFO, "Trim") \
    X(SOFT, "Soft") \
    X(NOISE, "SNR") \
    X(ANTENNA, "Ant") \
    X(BY_ITSELF, "auto") \
    X(ON_AIR, "Station") \
    X(BAND_FM, "FM broadcast") \
    X(BAND_LW, "Long wave") \
    X(BAND_MW, "Medium wave") \
    X(BAND_SW, "Short wave") \
    X(METRES, "%d m broadcast") \
    X(METRES_HAM, "%d m ham") \
    X(NOT_KEPT, "Not stored") \
    X(TAB_STATIONS, "Stations") \
    X(TAB_TEXT, "Text") \
    X(NO_TEXT, "No text from this station") \
    X(SEEKING, "Seeking") \
    X(NO_CHIP, "No radio chip") \
    X(NOBODY, "Nobody heard yet") \
    X(NO_PLACE, "Place not known") \
    X(NO_POSITION, "No position") \
    X(AUTO, "Auto %u min") \
    X(AUTO_OFF, "V/M: auto off") \
    X(SENT, "sent %s") \
    X(DISTANCE, "Distance") \
    X(LOCATOR, "Locator") \
    X(MY_PLACE, "My locator") \
    X(NO_SATS, "No satellite data") \
    X(NO_TIME, "Time not known") \
    X(NO_PASS, "No pass in 2 days") \
    X(IN_VIEW, "In view") \
    X(RISES_IN, "Rises in") \
    X(SETS_IN, "Sets in") \
    X(RISES, "Rises") \
    X(SETS, "Sets") \
    X(HIGHEST, "Highest") \
    X(ELEVATION, "Elevation") \
    X(AZIMUTH, "Azimuth") \
    X(WAY_OTHER, "Other") \
    X(ORBIT_AGE, "Data days") \
    X(ORBITS_OLD, "Orbits: %u days old") \
    X(NAME_1, "Local repeater") \
    X(NAME_2, "Calling") \
    X(NAME_3, "Local group") \
    X(NAME_4, "Simplex") \
    X(NAME_5, "Hotspot") \
    X(NAME_6, "Emergency") \
    X(NAME_7, "Convoy") \
    X(NAME_8, "Home") \
    X(NAME_9, "Work") \
    X(NAME_10, "Friends") \
    X(NAME_11, "Outdoors") \
    X(NAME_12, "Weather") \
    X(NAME_13, "Test") \
    X(NAME_14, "Repeater 1") \
    X(NAME_15, "Repeater 2") \
    X(NAME_16, "Repeater 3") \
    X(NAME_17, "Digital 1") \
    X(NAME_18, "Digital 2") \
    X(NAME_19, "Digital 3")
enum {
#define X(name, english) S_##name,
    TEXTS(X)
#undef X
    S_COUNT
};
#define TEXT_MOST 39                                          /* bytes of one text */
const char *text(int id);                                     /* S_; good until 11 others were asked for. Only for the task that draws */
void text_language(const char *code);                         /* "zh"; what is not there: English. Again after the files changed */
int text_languages(void);                                     /* English and those in the flash */
const char *text_language_code(int i);                        /* 0: "en"; good until the next call */
const char *text_language_name(int i);                        /* in its own letters, if the font is there */
