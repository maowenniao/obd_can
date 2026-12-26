#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KOLEOS_STATS_DAYS       7u
#define KOLEOS_STATS_BLOB_MAGIC 0x4B535431u /* 'KST1' */
#define KOLEOS_STATS_BLOB_VER   1u
#define KOLEOS_STATS_CSV_FILE   "DRIVE_LOG.CSV"
#define KOLEOS_STATS_CSV_TMP    "DRIVE_LOG.TMP"
#define KOLEOS_STATS_CSV_HEADER "date,distance_km,drive_sec,avg_kmh,max_kmh,trips\n"

typedef struct {
    uint32_t ymd;           /* YYYYMMDD from RTC, or 0 if RTC date unavailable */
    uint32_t distance_m;    /* Total meters driven on this day */
    uint32_t drive_sec;     /* Active driving / engine-running seconds on this day */
    uint16_t max_speed_x10; /* Peak speed in 0.1 km/h */
    uint16_t trips;         /* Trip count started on this day */
} koleos_day_stat_t;

typedef struct {
    uint32_t magic;
    uint16_t version;
    uint8_t count;
    uint8_t reserved;
    koleos_day_stat_t days[KOLEOS_STATS_DAYS];
} koleos_stats_blob_t;

typedef struct {
    koleos_day_stat_t days[KOLEOS_STATS_DAYS];
    uint8_t count;
    uint32_t last_tick_ms;
    bool have_tick;
    float frac_m;
    uint32_t frac_ms;
    bool trip_active;
    uint32_t off_idle_ms;
    uint32_t trip_distance_m;
    uint32_t trip_sec;
    bool dirty;
    bool sd_dirty;
} koleos_stats_t;

void koleos_stats_init(koleos_stats_t *s);
void koleos_stats_tick(koleos_stats_t *s, uint32_t now_ms, uint32_t ymd,
                       bool speed_valid, float speed_kmh,
                       bool rpm_valid, float rpm);
const koleos_day_stat_t *koleos_stats_today(const koleos_stats_t *s);
void koleos_stats_week_totals(const koleos_stats_t *s,
                              uint32_t *out_dist_m,
                              uint32_t *out_drive_sec,
                              uint16_t *out_max_speed_x10);
float koleos_stats_avg_kmh(const koleos_day_stat_t *d);
void koleos_stats_reset_today(koleos_stats_t *s, uint32_t ymd);
void koleos_stats_export_blob(const koleos_stats_t *s, koleos_stats_blob_t *out);
bool koleos_stats_import_blob(koleos_stats_t *s, const koleos_stats_blob_t *in);

bool koleos_stats_has_data(const koleos_stats_t *s);
bool koleos_stats_format_csv_row(const koleos_day_stat_t *d, char *out, size_t out_len);
bool koleos_stats_parse_csv_row(const char *line, koleos_day_stat_t *out);
bool koleos_stats_merge_csv_stream(const koleos_stats_t *s, uint32_t reset_ymd, bool has_reset,
                                   FILE *in_csv, FILE *out_csv, size_t *out_rows);
bool koleos_stats_import_csv_stream(koleos_stats_t *s, FILE *in_csv, bool *out_changed);

#ifdef __cplusplus
}
#endif
