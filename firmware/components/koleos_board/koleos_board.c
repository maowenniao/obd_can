#include "koleos_board.h"

#include "axp2101.h"
#include "bsp/esp-bsp.h"
#include "lvgl.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "koleos_imu.h"
#include "pcf85063a.h"

#include <dirent.h>
#include <limits.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *TAG = "koleos_board";

static _Atomic bool s_display_ready;
static _Atomic uint8_t s_brightness = 0xFF;
static void *s_dma_draw_buf;
static pcf85063a_dev_t s_rtc;
static _Atomic bool s_rtc_ready;
static SemaphoreHandle_t s_rtc_mux;
static _Atomic uint32_t s_rtc_sync_seq;
static axp2101_t s_pmu;
static SemaphoreHandle_t s_pmu_mux;
static axp2101_battery_t s_batt;
static axp2101_power_policy_t s_power_policy = AXP2101_PWR_ALLOW_CHARGE;
static esp_codec_dev_handle_t s_spk;
static SemaphoreHandle_t s_chime_sem;
static SemaphoreHandle_t s_spk_mux;
static bool s_codec_open;
static _Atomic bool s_sleep_requested;
static _Atomic int s_pending_sound;
static SemaphoreHandle_t s_sd_mux;
static _Atomic bool s_sd_detected;

typedef enum {
    KOLEOS_SND_NONE = 0,
    KOLEOS_SND_CVT,
    KOLEOS_SND_TL_TICK,
    KOLEOS_SND_TL_TICK_FINAL,
    KOLEOS_SND_TL_GO,
    KOLEOS_SND_BOOT,
    KOLEOS_SND_SHUTDOWN,
    KOLEOS_SND_SHIFT,
} koleos_sound_id_t;

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static float chime_envelope(int idx, int samples, int fade_samples)
{
    if (fade_samples <= 0) {
        return 1.0f;
    }
    if (idx < fade_samples) {
        return (float)idx / (float)fade_samples;
    }
    if (idx >= samples - fade_samples) {
        return (float)(samples - 1 - idx) / (float)fade_samples;
    }
    return 1.0f;
}

static int16_t s_pcm_buf[256]; /* 128 interleaved stereo frames */

static bool write_tone(int sample_rate, float freq_hz, int duration_ms, int fade_ms, float amp)
{
    const int frames_per_chunk = 128;
    const int samples = (sample_rate * duration_ms) / 1000;
    const int fade_samples = (sample_rate * fade_ms) / 1000;
    int written = 0;

    while (written < samples) {
        int n = samples - written;
        if (n > frames_per_chunk) {
            n = frames_per_chunk;
        }
        for (int i = 0; i < n; ++i) {
            int idx = written + i;
            float t = (float)idx / (float)sample_rate;
            float env = chime_envelope(idx, samples, fade_samples);
            int16_t sample = (int16_t)(sinf(2.0f * (float)M_PI * freq_hz * t) * amp * env);
            s_pcm_buf[2 * i] = sample;
            s_pcm_buf[2 * i + 1] = sample;
        }
        if (atomic_load(&s_sleep_requested) ||
            esp_codec_dev_write(s_spk, s_pcm_buf, n * 2 * (int)sizeof(int16_t)) != ESP_OK) {
            return false;
        }
        written += n;
    }
    return true;
}

static bool write_silence(int sample_rate, int duration_ms)
{
    const int frames_per_chunk = 128;
    const int silence_samples = (sample_rate * duration_ms) / 1000;
    int flushed = 0;

    memset(s_pcm_buf, 0, sizeof(s_pcm_buf));
    while (flushed < silence_samples) {
        int n = silence_samples - flushed;
        if (n > frames_per_chunk) {
            n = frames_per_chunk;
        }
        if (atomic_load(&s_sleep_requested) ||
            esp_codec_dev_write(s_spk, s_pcm_buf, n * 2 * (int)sizeof(int16_t)) != ESP_OK) {
            return false;
        }
        flushed += n;
    }
    return true;
}

static void chime_task(void *arg)
{
    (void)arg;
    const int sample_rate = 22050;

    while (1) {
        if (!s_chime_sem || xSemaphoreTake(s_chime_sem, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        koleos_sound_id_t snd = (koleos_sound_id_t)atomic_exchange(&s_pending_sound,
                                                                   (int)KOLEOS_SND_NONE);
        if (snd == KOLEOS_SND_NONE) {
            continue;
        }
        if (!s_spk_mux || xSemaphoreTake(s_spk_mux, portMAX_DELAY) != pdTRUE) {
            continue;
        }
        if (atomic_load(&s_sleep_requested) || s_spk == NULL) {
            xSemaphoreGive(s_spk_mux);
            continue;
        }

        esp_codec_dev_sample_info_t fs = {
            .sample_rate = 22050,
            .channel = 2,
            .bits_per_sample = 16,
        };
        if (esp_codec_dev_open(s_spk, &fs) != ESP_OK) {
            ESP_LOGW(TAG, "ES8311 open failed");
            xSemaphoreGive(s_spk_mux);
            continue;
        }
        s_codec_open = true;
        (void)esp_codec_dev_set_out_vol(s_spk, 70);
        (void)esp_codec_dev_set_out_mute(s_spk, false);

        switch (snd) {
        case KOLEOS_SND_BOOT:
            /* Renault dual-tone boot welcome chime: D5 (587Hz) -> A5 (880Hz) */
            if (write_tone(sample_rate, 587.3f, 75, 8, 11000.0f) &&
                write_silence(sample_rate, 25) &&
                write_tone(sample_rate, 880.0f, 130, 10, 12000.0f)) {
                (void)write_silence(sample_rate, 30);
            }
            break;
        case KOLEOS_SND_SHUTDOWN:
            /* Gentle descending shut-off chime: A5 (880Hz) -> F#5 (740Hz) -> D5 (587Hz) */
            if (write_tone(sample_rate, 880.0f, 75, 8, 10000.0f) &&
                write_silence(sample_rate, 20) &&
                write_tone(sample_rate, 739.9f, 75, 8, 9500.0f) &&
                write_silence(sample_rate, 20) &&
                write_tone(sample_rate, 587.3f, 110, 10, 9000.0f)) {
                (void)write_silence(sample_rate, 40);
            }
            break;
        case KOLEOS_SND_SHIFT:
            /* Crisp high shift reminder beep: D6 (1175Hz) */
            if (write_tone(sample_rate, 1174.7f, 70, 6, 11500.0f)) {
                (void)write_silence(sample_rate, 25);
            }
            break;
        case KOLEOS_SND_TL_TICK:
            if (write_tone(sample_rate, 660.0f, 80, 8, 10500.0f)) {
                (void)write_silence(sample_rate, 30);
            }
            break;
        case KOLEOS_SND_TL_TICK_FINAL:
            if (write_tone(sample_rate, 780.0f, 90, 8, 11500.0f)) {
                (void)write_silence(sample_rate, 30);
            }
            break;
        case KOLEOS_SND_TL_GO:
            /* Clear ascending dual-tone (A5 -> E6) for green light GO */
            if (write_tone(sample_rate, 880.0f, 100, 10, 12000.0f) &&
                write_silence(sample_rate, 30) &&
                write_tone(sample_rate, 1320.0f, 130, 12, 12500.0f)) {
                (void)write_silence(sample_rate, 40);
            }
            break;
        case KOLEOS_SND_CVT:
        default:
            if (write_tone(sample_rate, 880.0f, 125, 10, 12000.0f)) {
                (void)write_silence(sample_rate, 40);
            }
            break;
        }

        (void)esp_codec_dev_set_out_mute(s_spk, true);
        (void)esp_codec_dev_close(s_spk);
        s_codec_open = false;
        xSemaphoreGive(s_spk_mux);
    }
}

bool koleos_board_load_boot_anim(koleos_boot_anim_t *out)
{
    uint8_t hdr_buf[KOLEOS_KBA_HEADER_BYTES];
    char path[64];
    FILE *f = NULL;
    uint8_t *frames = NULL;
    bool ok = false;

    if (out == NULL) {
        return false;
    }
    memset(out, 0, sizeof(*out));

#ifdef BSP_SD_MOUNT_POINT
    if (s_sd_mux == NULL) {
        ESP_LOGW(TAG, "SD mutex unavailable; skipping boot animation read");
        return false;
    }
    (void)xSemaphoreTake(s_sd_mux, portMAX_DELAY);
    bool mounted = (bsp_sdcard_mount() == ESP_OK);
    if (!mounted) {
        atomic_store(&s_sd_detected, false);
        xSemaphoreGive(s_sd_mux);
        ESP_LOGI(TAG, "No SD card mounted; using built-in boot animation");
        return false;
    }
    atomic_store(&s_sd_detected, true);
    snprintf(path, sizeof(path), "%.48s/boot.kba", BSP_SD_MOUNT_POINT);
    f = fopen(path, "rb");
    if (f == NULL) {
        ESP_LOGI(TAG, "SD card ready; %s not found, using built-in boot animation", path);
        goto cleanup;
    }
    if (fread(hdr_buf, 1, sizeof(hdr_buf), f) != sizeof(hdr_buf)) {
        ESP_LOGW(TAG, "Boot animation header truncated");
        goto cleanup;
    }
    if (!koleos_kba_validate_header(hdr_buf, sizeof(hdr_buf), KOLEOS_BOOT_PSRAM_MAX, &out->header)) {
        ESP_LOGW(TAG, "Boot animation header invalid or exceeds PSRAM budget");
        goto cleanup;
    }
    frames = (uint8_t *)heap_caps_malloc(out->header.total_bytes,
                                         MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (frames == NULL) {
        ESP_LOGW(TAG, "PSRAM alloc failed for %lu-byte boot animation",
                 (unsigned long)out->header.total_bytes);
        goto cleanup;
    }
    {
        size_t offset = 0;
        while (offset < out->header.total_bytes) {
            size_t want = out->header.total_bytes - offset;
            if (want > 16384u) {
                want = 16384u;
            }
            size_t got = fread(frames + offset, 1, want, f);
            if (got == 0) {
                ESP_LOGW(TAG, "Boot animation read short at %u/%lu bytes",
                         (unsigned)offset, (unsigned long)out->header.total_bytes);
                goto cleanup;
            }
            offset += got;
        }
    }
    out->frames = frames;
    frames = NULL;
    ok = true;
    ESP_LOGI(TAG, "Loaded SD boot animation %ux%u %u frames @%u fps (%lu B PSRAM)",
             (unsigned)out->header.width, (unsigned)out->header.height,
             (unsigned)out->header.frame_count, (unsigned)out->header.fps,
             (unsigned long)out->header.total_bytes);

cleanup:
    if (f != NULL) {
        fclose(f);
    }
    if (frames != NULL) {
        free(frames);
    }
    /* Unmount immediately after boot read to reclaim ~20 KB internal SRAM for Wi-Fi OTA / audio. */
    if (mounted) {
        (void)bsp_sdcard_unmount();
    }
    xSemaphoreGive(s_sd_mux);
    if (!ok) {
        memset(out, 0, sizeof(*out));
    }
#else
    (void)hdr_buf;
    (void)path;
    (void)f;
    (void)frames;
    atomic_store(&s_sd_detected, false);
#endif
    return ok;
}

bool koleos_board_sd_detected(void)
{
    return atomic_load(&s_sd_detected);
}

#ifdef BSP_SD_MOUNT_POINT
static bool sd_name_is_safe(const char *name)
{
    size_t n;
    if (name == NULL || name[0] == '\0' || name[0] == '.') {
        return false;
    }
    if (strstr(name, "..") != NULL) {
        return false;
    }
    n = strlen(name);
    if (n == 0 || n > KOLEOS_SD_NAME_MAX) {
        return false;
    }
    for (size_t i = 0; i < n; ++i) {
        unsigned char c = (unsigned char)name[i];
        bool ok = (c >= 'A' && c <= 'Z') ||
                  (c >= 'a' && c <= 'z') ||
                  (c >= '0' && c <= '9') ||
                  c == '.' || c == '_' || c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static bool sd_join_path(const char *mount, const char *name, char *out, size_t out_len)
{
    size_t mlen;
    size_t nlen;
    if (mount == NULL || name == NULL || out == NULL || out_len == 0) {
        return false;
    }
    if (!sd_name_is_safe(name)) {
        return false;
    }
    mlen = strlen(mount);
    nlen = strlen(name);
    if (mlen == 0 || mlen + 1u + nlen + 1u > out_len) {
        return false;
    }
    memcpy(out, mount, mlen);
    out[mlen] = '/';
    memcpy(out + mlen + 1u, name, nlen);
    out[mlen + 1u + nlen] = '\0';
    return true;
}
#endif

koleos_sd_status_t koleos_board_list_sd_files(koleos_sd_file_info_t *out, size_t max_count,
                                              size_t *out_count)
{
    if (out_count != NULL) {
        *out_count = 0;
    }
    if (out == NULL || max_count == 0 || out_count == NULL) {
        return KOLEOS_SD_ERR_IO;
    }
#ifdef BSP_SD_MOUNT_POINT
    if (s_sd_mux == NULL) {
        return KOLEOS_SD_ERR_NO_CARD;
    }
    if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(3000)) != pdTRUE) {
        return KOLEOS_SD_ERR_BUSY;
    }
    koleos_sd_status_t res = KOLEOS_SD_OK;
    bool mounted = false;
    DIR *dir = NULL;
    size_t count = 0;

    if (bsp_sdcard_mount() != ESP_OK) {
        atomic_store(&s_sd_detected, false);
        res = KOLEOS_SD_ERR_NO_CARD;
        goto cleanup;
    }
    mounted = true;
    atomic_store(&s_sd_detected, true);

    dir = opendir(BSP_SD_MOUNT_POINT);
    if (dir == NULL) {
        res = KOLEOS_SD_ERR_IO;
        goto cleanup;
    }
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        char path[128];
        struct stat st;
        if (!sd_name_is_safe(ent->d_name) ||
            strcmp(ent->d_name, KOLEOS_STATS_CSV_TMP) == 0) {
            continue;
        }
        if (!sd_join_path(BSP_SD_MOUNT_POINT, ent->d_name, path, sizeof(path))) {
            continue;
        }
        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            continue;
        }
        if (st.st_size < 0 || (uint64_t)st.st_size > UINT32_MAX) {
            continue;
        }
        size_t slot = count;
        bool is_drive_log = (strcmp(ent->d_name, KOLEOS_STATS_CSV_FILE) == 0);
        if (count >= max_count) {
            /* Keep DRIVE_LOG.CSV and the lexicographically highest remaining filenames. */
            size_t min_idx = max_count;
            for (size_t i = 0; i < count; ++i) {
                if (strcmp(out[i].name, KOLEOS_STATS_CSV_FILE) == 0) {
                    continue;
                }
                if (min_idx == max_count || strcmp(out[i].name, out[min_idx].name) < 0) {
                    min_idx = i;
                }
            }
            if (min_idx == max_count || (!is_drive_log && strcmp(ent->d_name, out[min_idx].name) <= 0)) {
                continue;
            }
            slot = min_idx;
        } else {
            count++;
        }
        size_t nlen = strlen(ent->d_name);
        memcpy(out[slot].name, ent->d_name, nlen);
        out[slot].name[nlen] = '\0';
        out[slot].size = (uint32_t)st.st_size;
    }
    *out_count = count;

cleanup:
    if (dir != NULL) {
        (void)closedir(dir);
    }
    if (mounted) {
        (void)bsp_sdcard_unmount();
    }
    xSemaphoreGive(s_sd_mux);
    return res;
#else
    return KOLEOS_SD_ERR_NO_CARD;
#endif
}

koleos_sd_status_t koleos_board_stream_sd_file(const char *name,
                                               bool (*begin_cb)(uint32_t file_size, void *ctx),
                                               bool (*send_cb)(const uint8_t *buf, size_t len, void *ctx),
                                               void *ctx)
{
    if (send_cb == NULL) {
        return KOLEOS_SD_ERR_IO;
    }
#ifdef BSP_SD_MOUNT_POINT
    char path[128];
    if (!sd_join_path(BSP_SD_MOUNT_POINT, name, path, sizeof(path))) {
        return KOLEOS_SD_ERR_BAD_NAME;
    }
    if (s_sd_mux == NULL) {
        return KOLEOS_SD_ERR_NO_CARD;
    }

    size_t buf_cap = 65536u;
    uint8_t *buf = (uint8_t *)heap_caps_malloc(buf_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (buf == NULL) {
        buf_cap = 4096u;
        buf = (uint8_t *)heap_caps_malloc(buf_cap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    }
    if (buf == NULL) {
        buf_cap = 1024u;
        buf = (uint8_t *)malloc(buf_cap);
    }
    if (buf == NULL) {
        return KOLEOS_SD_ERR_IO;
    }

    koleos_sd_status_t res = KOLEOS_SD_OK;
    uint32_t offset = 0;
    uint32_t total_size = 0;
    bool size_known = false;
    bool began = false;

    while (1) {
        if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(3000)) != pdTRUE) {
            res = KOLEOS_SD_ERR_BUSY;
            break;
        }
        bool mounted = false;
        FILE *f = NULL;
        size_t got = 0;
        bool eof_reached = false;
        struct stat st;

        if (bsp_sdcard_mount() != ESP_OK) {
            atomic_store(&s_sd_detected, false);
            res = KOLEOS_SD_ERR_NO_CARD;
            goto sd_step_cleanup;
        }
        mounted = true;
        atomic_store(&s_sd_detected, true);

        if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
            res = KOLEOS_SD_ERR_NOT_FOUND;
            goto sd_step_cleanup;
        }
        if (st.st_size < 0 || (uint64_t)st.st_size > (uint64_t)LONG_MAX) {
            res = KOLEOS_SD_ERR_IO;
            goto sd_step_cleanup;
        }
        if (!size_known) {
            total_size = (uint32_t)st.st_size;
            size_known = true;
        } else if ((uint32_t)st.st_size != total_size || offset > total_size) {
            res = KOLEOS_SD_ERR_IO;
            goto sd_step_cleanup;
        }

        if (offset < total_size) {
            f = fopen(path, "rb");
            if (f == NULL) {
                res = KOLEOS_SD_ERR_NOT_FOUND;
                goto sd_step_cleanup;
            }
            if (offset > 0 && fseek(f, (long)offset, SEEK_SET) != 0) {
                res = KOLEOS_SD_ERR_IO;
                goto sd_step_cleanup;
            }
            uint32_t rem = total_size - offset;
            size_t want = (rem < (uint32_t)buf_cap) ? (size_t)rem : buf_cap;
            got = fread(buf, 1, want, f);
            if (got < want && ferror(f)) {
                res = KOLEOS_SD_ERR_IO;
                goto sd_step_cleanup;
            }
            eof_reached = (offset + (uint32_t)got >= total_size) || (got == 0);
        } else {
            eof_reached = true;
        }

    sd_step_cleanup:
        if (f != NULL) {
            (void)fclose(f);
        }
        if (mounted) {
            (void)bsp_sdcard_unmount();
        }
        xSemaphoreGive(s_sd_mux);

        if (res != KOLEOS_SD_OK) {
            break;
        }
        if (!began) {
            began = true;
            if (begin_cb != NULL && !begin_cb(total_size, ctx)) {
                res = KOLEOS_SD_ERR_IO;
                break;
            }
        }
        size_t sent = 0;
        while (sent < got) {
            size_t chunk = got - sent;
            if (chunk > 4096u) {
                chunk = 4096u;
            }
            if (!send_cb(buf + sent, chunk, ctx)) {
                res = KOLEOS_SD_ERR_IO;
                break;
            }
            sent += chunk;
        }
        if (res != KOLEOS_SD_OK) {
            break;
        }
        offset += (uint32_t)got;
        if (eof_reached) {
            break;
        }
    }

    free(buf);
    return res;
#else
    (void)name;
    (void)begin_cb;
    (void)ctx;
    return KOLEOS_SD_ERR_NO_CARD;
#endif
}

koleos_sd_status_t koleos_board_delete_sd_file(const char *name)
{
#ifdef BSP_SD_MOUNT_POINT
    char path[128];
    if (!sd_join_path(BSP_SD_MOUNT_POINT, name, path, sizeof(path))) {
        return KOLEOS_SD_ERR_BAD_NAME;
    }
    if (s_sd_mux == NULL) {
        return KOLEOS_SD_ERR_NO_CARD;
    }
    if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(3000)) != pdTRUE) {
        return KOLEOS_SD_ERR_BUSY;
    }
    koleos_sd_status_t res = KOLEOS_SD_OK;
    bool mounted = false;
    struct stat st;

    if (bsp_sdcard_mount() != ESP_OK) {
        atomic_store(&s_sd_detected, false);
        res = KOLEOS_SD_ERR_NO_CARD;
        goto cleanup;
    }
    mounted = true;
    atomic_store(&s_sd_detected, true);

    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        res = KOLEOS_SD_ERR_NOT_FOUND;
        goto cleanup;
    }
    if (unlink(path) != 0) {
        res = KOLEOS_SD_ERR_IO;
    }

cleanup:
    if (mounted) {
        (void)bsp_sdcard_unmount();
    }
    xSemaphoreGive(s_sd_mux);
    return res;
#else
    (void)name;
    return KOLEOS_SD_ERR_NO_CARD;
#endif
}

bool koleos_board_load_sd_stats(koleos_stats_t *stats, bool *out_needs_sd_sync)
{
    if (out_needs_sd_sync != NULL) {
        *out_needs_sd_sync = false;
    }
    if (stats == NULL) {
        return false;
    }
#ifdef BSP_SD_MOUNT_POINT
    if (s_sd_mux == NULL) {
        return false;
    }
    if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(3000)) != pdTRUE) {
        return false;
    }
    bool ok = false;
    bool mounted = false;
    FILE *f = NULL;
    char csv_path[96];
    char tmp_path[96];

    if (bsp_sdcard_mount() != ESP_OK) {
        atomic_store(&s_sd_detected, false);
        goto cleanup;
    }
    mounted = true;
    atomic_store(&s_sd_detected, true);

    if (!sd_join_path(BSP_SD_MOUNT_POINT, KOLEOS_STATS_CSV_FILE, csv_path, sizeof(csv_path)) ||
        !sd_join_path(BSP_SD_MOUNT_POINT, KOLEOS_STATS_CSV_TMP, tmp_path, sizeof(tmp_path))) {
        goto cleanup;
    }

    f = fopen(csv_path, "rb");
    if (f == NULL) {
        f = fopen(tmp_path, "rb");
    }
    if (f == NULL) {
        if (out_needs_sd_sync != NULL) {
            *out_needs_sd_sync = koleos_stats_has_data(stats);
        }
        goto cleanup;
    }

    bool changed = false;
    ok = koleos_stats_import_csv_stream(stats, f, &changed);
    if (out_needs_sd_sync != NULL) {
        *out_needs_sd_sync = !ok && koleos_stats_has_data(stats);
    }
    if (ok && changed) {
        ESP_LOGI(TAG, "Restored daily driving stats from %s", KOLEOS_STATS_CSV_FILE);
    }

cleanup:
    if (f != NULL) {
        (void)fclose(f);
    }
    if (mounted) {
        (void)bsp_sdcard_unmount();
    }
    xSemaphoreGive(s_sd_mux);
    return ok;
#else
    return false;
#endif
}

bool koleos_board_save_sd_stats(const koleos_stats_t *stats, uint32_t reset_ymd, bool has_reset)
{
    if (stats == NULL) {
        return false;
    }
#ifdef BSP_SD_MOUNT_POINT
    if (s_sd_mux == NULL) {
        return false;
    }
    if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(3000)) != pdTRUE) {
        ESP_LOGW(TAG, "SD mutex timeout; skipping daily stats save");
        return false;
    }
    bool ok = false;
    bool mounted = false;
    FILE *in_f = NULL;
    FILE *tmp_f = NULL;
    char csv_path[96];
    char tmp_path[96];
    struct stat st;

    if (bsp_sdcard_mount() != ESP_OK) {
        atomic_store(&s_sd_detected, false);
        goto cleanup;
    }
    mounted = true;
    atomic_store(&s_sd_detected, true);

    if (!sd_join_path(BSP_SD_MOUNT_POINT, KOLEOS_STATS_CSV_FILE, csv_path, sizeof(csv_path)) ||
        !sd_join_path(BSP_SD_MOUNT_POINT, KOLEOS_STATS_CSV_TMP, tmp_path, sizeof(tmp_path))) {
        goto cleanup;
    }

    if (stat(csv_path, &st) != 0 && stat(tmp_path, &st) == 0 && st.st_size > 0) {
        (void)rename(tmp_path, csv_path);
    }

    in_f = fopen(csv_path, "rb");
    tmp_f = fopen(tmp_path, "wb");
    if (tmp_f == NULL) {
        ESP_LOGW(TAG, "Failed to open %s for daily stats", tmp_path);
        goto cleanup;
    }

    size_t rows = 0u;
    ok = koleos_stats_merge_csv_stream(stats, reset_ymd, has_reset, in_f, tmp_f, &rows);
    if (in_f != NULL) {
        (void)fclose(in_f);
        in_f = NULL;
    }
    if (fflush(tmp_f) != 0 || ferror(tmp_f)) {
        ok = false;
    }
    if (fclose(tmp_f) != 0) {
        ok = false;
    }
    tmp_f = NULL;

    if (!ok) {
        (void)unlink(tmp_path);
        goto cleanup;
    }

    (void)unlink(csv_path);
    if (rename(tmp_path, csv_path) != 0) {
        ESP_LOGW(TAG, "Failed to rename %s -> %s", tmp_path, csv_path);
        ok = false;
        goto cleanup;
    }
    ESP_LOGI(TAG, "Saved %u daily driving records to %s",
             (unsigned)rows, KOLEOS_STATS_CSV_FILE);

cleanup:
    if (in_f != NULL) {
        (void)fclose(in_f);
    }
    if (tmp_f != NULL) {
        (void)fclose(tmp_f);
        (void)unlink(tmp_path);
    }
    if (mounted) {
        (void)bsp_sdcard_unmount();
    }
    xSemaphoreGive(s_sd_mux);
    return ok;
#else
    (void)reset_ymd;
    (void)has_reset;
    return false;
#endif
}

bool koleos_board_open_can_log(FILE **out_f, char *out_name, size_t out_name_len)
{
    if (out_f != NULL) {
        *out_f = NULL;
    }
    if (out_name != NULL && out_name_len > 0) {
        out_name[0] = '\0';
    }
    if (out_f == NULL) {
        return false;
    }
#ifdef BSP_SD_MOUNT_POINT
    if (s_sd_mux == NULL) {
        return false;
    }
    if (xSemaphoreTake(s_sd_mux, pdMS_TO_TICKS(1500)) != pdTRUE) {
        ESP_LOGW(TAG, "SD mutex timeout; cannot open CAN log");
        return false;
    }
    if (bsp_sdcard_mount() != ESP_OK) {
        atomic_store(&s_sd_detected, false);
        xSemaphoreGive(s_sd_mux);
        return false;
    }
    atomic_store(&s_sd_detected, true);

    char name[24] = {0};
    char path[96] = {0};
    bool found = false;
    for (unsigned idx = 1u; idx <= 999u; ++idx) {
        struct stat st;
        snprintf(name, sizeof(name), "SWC%03u.CSV", idx);
        if (!sd_join_path(BSP_SD_MOUNT_POINT, name, path, sizeof(path))) {
            continue;
        }
        if (stat(path, &st) != 0) {
            found = true;
            break;
        }
    }
    if (!found) {
        (void)bsp_sdcard_unmount();
        xSemaphoreGive(s_sd_mux);
        return false;
    }

    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        ESP_LOGW(TAG, "Failed to open %s", path);
        (void)bsp_sdcard_unmount();
        xSemaphoreGive(s_sd_mux);
        return false;
    }

    char dt[32] = {0};
    if (!koleos_board_get_datetime_str(dt, sizeof(dt))) {
        snprintf(dt, sizeof(dt), "unknown");
    }
    (void)fprintf(f, "# koleos_can_log v2 (swc_temp, RX only)\n");
    (void)fprintf(f, "# datetime: %s\n", dt);
    (void)fputs("t_ms,dir,id,dlc,data\n", f);
    (void)fflush(f);

    if (out_name != NULL && out_name_len > 0) {
        snprintf(out_name, out_name_len, "%s", name);
    }
    *out_f = f;
    ESP_LOGI(TAG, "Temporary CAN log started: %s", name);
    /* Keep s_sd_mux held until koleos_board_close_can_log(). */
    return true;
#else
    return false;
#endif
}

void koleos_board_close_can_log(FILE *f)
{
#ifdef BSP_SD_MOUNT_POINT
    if (f != NULL) {
        (void)fflush(f);
        (void)fclose(f);
    }
    (void)bsp_sdcard_unmount();
    if (s_sd_mux != NULL) {
        xSemaphoreGive(s_sd_mux);
    }
    ESP_LOGI(TAG, "Temporary CAN log closed");
#else
    (void)f;
#endif
}

void koleos_board_free_boot_anim(koleos_boot_anim_t *anim)
{
    if (anim == NULL) {
        return;
    }
    if (anim->frames != NULL) {
        free(anim->frames);
    }
    memset(anim, 0, sizeof(*anim));
}

bool koleos_board_lock(void)
{
    return bsp_display_lock((uint32_t)-1) == ESP_OK;
}

void koleos_board_unlock(void)
{
    bsp_display_unlock();
}

bool koleos_board_display_ready(void)
{
    return atomic_load(&s_display_ready);
}

void koleos_board_set_brightness(uint8_t percent)
{
    if (percent > 100) {
        percent = 100;
    }
    if (percent == atomic_load(&s_brightness)) {
        return;
    }
    if (!atomic_load(&s_display_ready)) {
        atomic_store(&s_brightness, percent);
        return;
    }

    /* Waveshare BSP 3.0.1 writes CO5300 cmd 0x51 with
     * esp_lcd_panel_io_tx_param() and does not take the LVGL lock.
     * That SPI helper waits forever for in-flight QSPI color DMA, so it
     * must not overlap lv_timer_handler() on the adapter worker.
     * esp_lv_adapter_lock() is a recursive mutex, so callers that already
     * hold koleos_board_lock() can nest this take safely. */
    if (!koleos_board_lock()) {
        return;
    }
    atomic_store(&s_brightness, percent);
    (void)bsp_display_brightness_set(percent);
    koleos_board_unlock();
}

uint8_t koleos_board_brightness(void)
{
    uint8_t b = atomic_load(&s_brightness);
    return (b == 0xFF) ? 0 : b;
}

bool koleos_board_read_attitude(koleos_attitude_t *out)
{
    if (out == NULL) {
        return false;
    }
    out->valid = false;
    out->roll_deg = 0.0f;
    out->pitch_deg = 0.0f;
    if (!koleos_imu_read_attitude(&out->roll_deg, &out->pitch_deg)) {
        return false;
    }
    out->valid = true;
    return true;
}

static void trigger_sound(koleos_sound_id_t snd)
{
    if (s_chime_sem && !atomic_load(&s_sleep_requested)) {
        atomic_store(&s_pending_sound, (int)snd);
        xSemaphoreGive(s_chime_sem);
    }
}

void koleos_board_chime(void)
{
    trigger_sound(KOLEOS_SND_CVT);
}

void koleos_board_play_boot_chime(void)
{
    trigger_sound(KOLEOS_SND_BOOT);
}

void koleos_board_play_shutdown_chime(void)
{
    trigger_sound(KOLEOS_SND_SHUTDOWN);
}

void koleos_board_play_shift_beep(void)
{
    trigger_sound(KOLEOS_SND_SHIFT);
}

void koleos_board_play_tl_tick(bool final_sec)
{
    trigger_sound(final_sec ? KOLEOS_SND_TL_TICK_FINAL : KOLEOS_SND_TL_TICK);
}

void koleos_board_play_tl_go(void)
{
    trigger_sound(KOLEOS_SND_TL_GO);
}

bool koleos_board_sample_battery(void)
{
    axp2101_battery_t next;
    axp2101_battery_clear(&next);
    if (s_pmu_mux == NULL || xSemaphoreTake(s_pmu_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    bool ok = axp2101_read_battery(&s_pmu, &next) == ESP_OK;
    if (!ok) {
        axp2101_battery_clear(&next);
    }
    s_batt = next;
    xSemaphoreGive(s_pmu_mux);
    return ok && next.valid;
}

void koleos_board_copy_battery(axp2101_battery_t *out)
{
    if (out == NULL) {
        return;
    }
    if (s_pmu_mux != NULL && xSemaphoreTake(s_pmu_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
        *out = s_batt;
        xSemaphoreGive(s_pmu_mux);
    } else {
        axp2101_battery_clear(out);
    }
}

axp2101_power_policy_t koleos_board_apply_power_policy(bool engine_off)
{
    axp2101_power_policy_t cur = AXP2101_PWR_ALLOW_CHARGE;
    axp2101_power_policy_t policy = AXP2101_PWR_ALLOW_CHARGE;
    axp2101_battery_t batt_snap;
    bool changed = false;

    if (s_pmu_mux == NULL || xSemaphoreTake(s_pmu_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return koleos_board_power_policy();
    }
    batt_snap = s_batt;
    cur = s_power_policy;
    policy = axp2101_choose_power_policy(&batt_snap, engine_off, cur);
    bool allow_chg = axp2101_policy_allows_charging(policy);
    changed = (policy != cur);
    if (axp2101_set_charging_enabled(&s_pmu, allow_chg) == ESP_OK) {
        s_power_policy = policy;
        cur = policy;
    }
    xSemaphoreGive(s_pmu_mux);

    if (changed) {
        ESP_LOGI(TAG, "Power policy: %s (bat_present=%d valid=%d pct=%u%%)",
                 axp2101_power_policy_label(policy),
                 batt_snap.bat_present ? 1 : 0,
                 batt_snap.valid ? 1 : 0,
                 (unsigned)batt_snap.percent);
    }
    return cur;
}

axp2101_power_policy_t koleos_board_power_policy(void)
{
    axp2101_power_policy_t cur = AXP2101_PWR_ALLOW_CHARGE;
    if (s_pmu_mux != NULL && xSemaphoreTake(s_pmu_mux, pdMS_TO_TICKS(20)) == pdTRUE) {
        cur = s_power_policy;
        xSemaphoreGive(s_pmu_mux);
    }
    return cur;
}

void koleos_board_pmu_prepare_sleep(void)
{
    atomic_store(&s_sleep_requested, true);
    koleos_board_set_brightness(0);
    if (koleos_board_lock()) {
        atomic_store(&s_display_ready, false);
        lv_disp_t *lv_disp = lv_disp_get_default();
        if (lv_disp != NULL && lv_disp->refr_timer != NULL) {
            lv_timer_pause(lv_disp->refr_timer);
        }
        lv_indev_t *indev = bsp_display_get_input_dev();
        if (indev != NULL && indev->driver != NULL && indev->driver->read_timer != NULL) {
            lv_timer_pause(indev->driver->read_timer);
        }
        koleos_board_unlock();
    } else {
        atomic_store(&s_display_ready, false);
    }
    if (s_spk_mux && xSemaphoreTake(s_spk_mux, pdMS_TO_TICKS(500)) == pdTRUE) {
        if (s_spk && s_codec_open) {
            (void)esp_codec_dev_close(s_spk);
            s_codec_open = false;
        }
        xSemaphoreGive(s_spk_mux);
    }
    if (s_pmu_mux && xSemaphoreTake(s_pmu_mux, pdMS_TO_TICKS(50)) == pdTRUE) {
        /* Refresh battery reading once before deep sleep so we never pause
         * charging on a stale or missing battery. Deep sleep still proceeds
         * as the double safeguard. */
        axp2101_battery_t fresh;
        if (axp2101_read_battery(&s_pmu, &fresh) == ESP_OK) {
            s_batt = fresh;
        }
        axp2101_power_policy_t policy = axp2101_choose_power_policy(&s_batt, true, s_power_policy);
        if (axp2101_set_charging_enabled(&s_pmu, axp2101_policy_allows_charging(policy)) == ESP_OK) {
            s_power_policy = policy;
        }
        ESP_LOGI(TAG, "Sleep power policy: %s", axp2101_power_policy_label(policy));
        (void)axp2101_prepare_sleep(&s_pmu);
        xSemaphoreGive(s_pmu_mux);
    }
}

int koleos_board_hour_local(void)
{
    if (!atomic_load(&s_rtc_ready) || s_rtc_mux == NULL) {
        return -1;
    }
    pcf85063a_datetime_t now = {0};
    if (xSemaphoreTake(s_rtc_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return -1;
    }
    esp_err_t err = pcf85063a_get_time_date(&s_rtc, &now);
    xSemaphoreGive(s_rtc_mux);
    if (err != ESP_OK || now.hour > 23) {
        return -1;
    }
    return (int)now.hour;
}

uint32_t koleos_board_date_ymd(void)
{
    if (!atomic_load(&s_rtc_ready) || s_rtc_mux == NULL) {
        return 0u;
    }
    pcf85063a_datetime_t now = {0};
    if (xSemaphoreTake(s_rtc_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return 0u;
    }
    esp_err_t err = pcf85063a_get_time_date(&s_rtc, &now);
    xSemaphoreGive(s_rtc_mux);
    if (err != ESP_OK) {
        return 0u;
    }
    if (now.year < 2024u || now.month < 1u || now.month > 12u || now.day < 1u || now.day > 31u) {
        return 0u;
    }
    return ((uint32_t)now.year * 10000u) + ((uint32_t)now.month * 100u) + (uint32_t)now.day;
}

bool koleos_board_set_datetime(int year, int month, int day, int hour, int min, int sec, int dotw)
{
    if (!atomic_load(&s_rtc_ready) || s_rtc_mux == NULL) {
        return false;
    }
    if (year < 2024 || year > 2099 ||
        month < 1 || month > 12 ||
        day < 1 || day > 31 ||
        hour < 0 || hour > 23 ||
        min < 0 || min > 59 ||
        sec < 0 || sec > 59) {
        return false;
    }
    if (dotw < 0 || dotw > 6) {
        dotw = 0;
    }
    pcf85063a_datetime_t dt = {
        .year = (uint16_t)year,
        .month = (uint8_t)month,
        .day = (uint8_t)day,
        .dotw = (uint8_t)dotw,
        .hour = (uint8_t)hour,
        .min = (uint8_t)min,
        .sec = (uint8_t)sec,
    };
    if (xSemaphoreTake(s_rtc_mux, pdMS_TO_TICKS(50)) != pdTRUE) {
        return false;
    }
    esp_err_t err = pcf85063a_set_time_date(&s_rtc, dt);
    xSemaphoreGive(s_rtc_mux);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "PCF85063 set time failed: %s", esp_err_to_name(err));
        return false;
    }
    atomic_fetch_add(&s_rtc_sync_seq, 1u);
    ESP_LOGI(TAG, "PCF85063 synced: %04d-%02d-%02d %02d:%02d:%02d",
             year, month, day, hour, min, sec);
    return true;
}

bool koleos_board_get_datetime_str(char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len == 0) {
        return false;
    }
    buf[0] = '\0';
    if (!atomic_load(&s_rtc_ready) || s_rtc_mux == NULL) {
        return false;
    }
    pcf85063a_datetime_t now = {0};
    if (xSemaphoreTake(s_rtc_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    esp_err_t err = pcf85063a_get_time_date(&s_rtc, &now);
    xSemaphoreGive(s_rtc_mux);
    if (err != ESP_OK ||
        now.year < 2024u || now.month < 1u || now.month > 12u ||
        now.day < 1u || now.day > 31u || now.hour > 23u || now.min > 59u) {
        return false;
    }
    snprintf(buf, buf_len, "%04u-%02u-%02u %02u:%02u",
             (unsigned)now.year, (unsigned)now.month, (unsigned)now.day,
             (unsigned)now.hour, (unsigned)now.min);
    return true;
}

bool koleos_board_get_time_str(char *buf, size_t buf_len)
{
    if (buf == NULL || buf_len == 0) {
        return false;
    }
    buf[0] = '\0';
    if (!atomic_load(&s_rtc_ready) || s_rtc_mux == NULL) {
        return false;
    }
    pcf85063a_datetime_t now = {0};
    if (xSemaphoreTake(s_rtc_mux, pdMS_TO_TICKS(20)) != pdTRUE) {
        return false;
    }
    esp_err_t err = pcf85063a_get_time_date(&s_rtc, &now);
    xSemaphoreGive(s_rtc_mux);
    if (err != ESP_OK ||
        now.year < 2024u || now.month < 1u || now.month > 12u ||
        now.day < 1u || now.day > 31u ||
        now.hour > 23u || now.min > 59u || now.sec > 59u) {
        return false;
    }
    snprintf(buf, buf_len, "%04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)now.year, (unsigned)now.month, (unsigned)now.day,
             (unsigned)now.hour, (unsigned)now.min, (unsigned)now.sec);
    return true;
}

uint32_t koleos_board_rtc_sync_seq(void)
{
    return atomic_load(&s_rtc_sync_seq);
}

bool koleos_board_init(void)
{
    ESP_LOGI(TAG, "Waveshare ESP32-S3-Touch-AMOLED-1.75 bring-up");
    ESP_LOGI(TAG, "I2C SCL=%d SDA=%d reserved; TWAI TX=%d RX=%d",
             KOLEOS_PIN_I2C_SCL, KOLEOS_PIN_I2C_SDA, KOLEOS_PIN_TWAI_TX, KOLEOS_PIN_TWAI_RX);

    atomic_store(&s_sleep_requested, false);
    atomic_store(&s_pending_sound, (int)KOLEOS_SND_NONE);
    axp2101_battery_clear(&s_batt);
    s_power_policy = AXP2101_PWR_ALLOW_CHARGE;
    if (s_pmu_mux == NULL) {
        s_pmu_mux = xSemaphoreCreateMutex();
        if (s_pmu_mux == NULL) {
            ESP_LOGW(TAG, "PMU mutex create failed");
        }
    }
    if (s_rtc_mux == NULL) {
        s_rtc_mux = xSemaphoreCreateMutex();
        if (s_rtc_mux == NULL) {
            ESP_LOGW(TAG, "RTC mutex create failed");
        }
    }
    if (s_sd_mux == NULL) {
        s_sd_mux = xSemaphoreCreateMutex();
        if (s_sd_mux == NULL) {
            ESP_LOGW(TAG, "SD mutex create failed");
        }
    }

    if (bsp_i2c_init() != ESP_OK) {
        ESP_LOGE(TAG, "Shared I2C init failed");
        return false;
    }

    /* Upside-down mount: rotate the UI and touch 180°.
     *
     * Waveshare BSP 3.0.1 drives this QSPI CO5300 through esp_lvgl_adapter
     * PANEL_IF_OTHER. That path ignores adapter/LVGL software rotation
     * (sw_rotate is unset, and lv_disp_set_rotation(LV_DISP_ROT_180) would
     * only invert LVGL pointer coordinates). CO5300 implements hardware
     * MADCTL mirror, and CST9217 has no HW mirror callbacks, so
     * esp_lcd_touch applies mirror_x/y in software.
     *
     * Display: bsp_display_rotation_set(BSP_DISPLAY_ROTATE_180) writes
     * MADCTL 0xC0, the same MX|MY bits as esp_lcd_panel_mirror(true, true).
     * Touch: BSP defaults are mirror_x=1, mirror_y=1; 180° inverts both so
     * taps and swipes stay aligned with the rotated pixels.
     */
    bsp_display_cfg_t disp_cfg = {
        .lv_adapter_cfg = ESP_LV_ADAPTER_DEFAULT_CONFIG(),
        .rotation = ESP_LV_ADAPTER_ROTATE_0,
        .tear_avoid_mode = ESP_LV_ADAPTER_TEAR_AVOID_MODE_NONE,
        .touch_flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
    };
    /* Place the 8 KB LVGL adapter worker stack in Octal PSRAM so internal
     * DMA SRAM stays reserved for CO5300 QSPI bounce buffers. */
    disp_cfg.lv_adapter_cfg.stack_in_psram = true;
    lv_display_t *disp = bsp_display_start_with_config(&disp_cfg);
    if (disp == NULL) {
        ESP_LOGE(TAG, "CO5300/CST9217 display start failed");
        return false;
    }

    /* bsp_display_start_with_config() starts the LVGL worker before it
     * returns. Take the adapter lock before MADCTL / brightness so the
     * worker cannot enter lv_timer_handler() and queue QSPI color DMA
     * while app_main issues polling tx_param commands. */
    if (!koleos_board_lock()) {
        ESP_LOGE(TAG, "LVGL lock failed after display start");
        return false;
    }
    if (bsp_display_rotation_set(BSP_DISPLAY_ROTATE_180) != ESP_OK) {
        ESP_LOGE(TAG, "CO5300 180° MADCTL rotation failed");
        koleos_board_unlock();
        return false;
    }

    /* Waveshare BSP 3.0.1 puts LVGL's 466x50x2 = 46,600 B draw strip in
     * PSRAM, forcing panel_io_spi_tx_color() to dynamically allocate a 46.6 KB
     * contiguous internal DMA bounce buffer on every flush. Once Wi-Fi and BLE
     * reserve internal RAM, that dynamic alloc fails with ESP_ERR_NO_MEM.
     * Switch LVGL to a fixed 16-line (14,912 B) internal DMA strip allocated
     * once at boot so QSPI sends directly from DMA SRAM with zero runtime
     * bounce-buffer allocation. */
    lv_disp_t *lv_disp = lv_disp_get_default();
    if (lv_disp && lv_disp->driver && lv_disp->driver->draw_buf &&
        lv_disp->driver->hor_res > 0) {
        const uint32_t strip_lines = 16u;
        const uint32_t px_cnt = (uint32_t)lv_disp->driver->hor_res * strip_lines;
        if (s_dma_draw_buf == NULL) {
            s_dma_draw_buf = heap_caps_calloc(px_cnt, sizeof(lv_color_t),
                                              MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
        }
        if (s_dma_draw_buf != NULL) {
            lv_disp_draw_buf_init(lv_disp->driver->draw_buf, s_dma_draw_buf, NULL, px_cnt);
            ESP_LOGI(TAG, "LVGL internal DMA strip: %ux%u (%u B)",
                     (unsigned)lv_disp->driver->hor_res, (unsigned)strip_lines,
                     (unsigned)(px_cnt * sizeof(lv_color_t)));
        } else {
            ESP_LOGW(TAG, "LVGL internal DMA strip alloc failed; using BSP buffer");
        }
    }

    /* Replace LVGL default theme white screen with black and keep brightness
     * at 0 until koleos_ui_init() populates the boot overlay cleanly. */
    {
        lv_obj_t *scr = lv_scr_act();
        if (scr != NULL) {
            lv_obj_set_style_bg_color(scr, lv_color_black(), 0);
            lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
            lv_obj_set_style_border_width(scr, 0, 0);
            lv_obj_set_style_pad_all(scr, 0, 0);
        }
    }
    ESP_LOGI(TAG, "Display and CST9217 touch rotated 180° for upside-down mount");
    ESP_LOGI(TAG, "Internal DMA heap: free=%u largest=%u",
             (unsigned)heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL),
             (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL));
    atomic_store(&s_display_ready, true);
    koleos_board_set_brightness(0);

    /* 30 ms touch/refresh periods make the tileview trail the finger. */
    if (lv_disp && lv_disp->refr_timer) {
        lv_timer_set_period(lv_disp->refr_timer, 10);
    }
    lv_indev_t *indev = bsp_display_get_input_dev();
    if (indev && indev->driver && indev->driver->read_timer) {
        lv_timer_set_period(indev->driver->read_timer, 10);
    }
    koleos_board_unlock();

    /* Reuse the BSP master already started on GPIO 14/15. Never create a
     * second I2C driver on those pins. Waveshare BSP 3.0.1 does not touch
     * AXP2101; this driver only adds a device on the shared handle. */
    i2c_master_bus_handle_t bus = bsp_i2c_get_handle();

    if (axp2101_init(&s_pmu, bus) != ESP_OK) {
        ESP_LOGW(TAG, "AXP2101 init failed");
    } else {
        (void)koleos_board_sample_battery();
    }

    /* QMI8658 is owned by koleos_imu on this same shared bus handle. */

    if (pcf85063a_init(&s_rtc, bus, PCF85063A_ADDRESS) == ESP_OK) {
        atomic_store(&s_rtc_ready, true);
        ESP_LOGI(TAG, "PCF85063 ready, hour=%d", koleos_board_hour_local());
    } else {
        ESP_LOGW(TAG, "PCF85063 init failed");
    }

    s_spk = bsp_audio_codec_speaker_init();
    if (s_spk == NULL) {
        ESP_LOGW(TAG, "ES8311 speaker init failed");
    } else {
        (void)esp_codec_dev_set_out_mute(s_spk, true);
        s_chime_sem = xSemaphoreCreateBinary();
        s_spk_mux = xSemaphoreCreateMutex();
        if (!s_chime_sem || !s_spk_mux) {
            ESP_LOGW(TAG, "ES8311 sync objects create failed");
            if (s_chime_sem) {
                vSemaphoreDelete(s_chime_sem);
                s_chime_sem = NULL;
            }
            if (s_spk_mux) {
                vSemaphoreDelete(s_spk_mux);
                s_spk_mux = NULL;
            }
        } else if (xTaskCreate(chime_task, "chime", 4096, NULL, 4, NULL) != pdPASS) {
            ESP_LOGW(TAG, "ES8311 chime task create failed");
            vSemaphoreDelete(s_chime_sem);
            s_chime_sem = NULL;
            vSemaphoreDelete(s_spk_mux);
            s_spk_mux = NULL;
        } else {
            ESP_LOGI(TAG, "ES8311 speaker ready");
        }
    }

    return true;
}
