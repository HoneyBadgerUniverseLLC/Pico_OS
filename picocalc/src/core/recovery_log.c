#include "core/recovery_log.h"

#include <string.h>

static uint16_t get_u16(const uint8_t *p) {
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static uint32_t get_u32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t get_u64(const uint8_t *p) {
    return (uint64_t)get_u32(p) | ((uint64_t)get_u32(p + 4) << 32);
}

static void put_u16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put_u32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static void put_u64(uint8_t *p, uint64_t v) {
    put_u32(p, (uint32_t)v);
    put_u32(p + 4, (uint32_t)(v >> 32));
}

uint32_t recovery_log_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++)
            crc = (crc >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

static uint16_t log_capacity(uint32_t log_sectors) {
    if (log_sectors < 2) return 0;
    uint32_t slots = log_sectors - 1u;
    if (slots > RECOVERY_LOG_MAX_RECORDS) slots = RECOVERY_LOG_MAX_RECORDS;
    return (uint16_t)slots;
}

static bool readable_geometry(const recovery_log_io_t *io, uint32_t log_lba, uint32_t log_sectors) {
    if (!io || !io->read_sector) return false;
    if (io->media_sectors == 0) return false;
    if (log_sectors < 2 || log_sectors > RECOVERY_LOG_MAX_SECTORS) return false;
    if (log_lba >= io->media_sectors) return false;
    if (log_sectors > io->media_sectors - log_lba) return false;
    return true;
}

static bool valid_geometry(const recovery_log_io_t *io, uint32_t lba, uint32_t sectors) {
    return readable_geometry(io, lba, sectors) && io->write_sector;
}

static bool lba_in_log(uint32_t lba, uint32_t log_lba, uint32_t log_sectors) {
    return lba >= log_lba && lba - log_lba < log_sectors;
}

static void build_header(uint8_t header[RECOVERY_LOG_SECTOR_SIZE], uint8_t state,
                         uint64_t volume_id, uint32_t generation, uint32_t log_lba,
                         uint32_t log_sectors, uint32_t media_sectors, uint16_t count,
                         const uint32_t *target_lba, const uint32_t *data_crc) {
    memset(header, 0, RECOVERY_LOG_SECTOR_SIZE);
    memcpy(header + RECOVERY_LOG_OFF_MAGIC, RECOVERY_LOG_MAGIC, RECOVERY_LOG_MAGIC_LEN);
    put_u16(header + RECOVERY_LOG_OFF_VERSION, RECOVERY_LOG_VERSION);
    header[RECOVERY_LOG_OFF_STATE] = state;
    put_u64(header + RECOVERY_LOG_OFF_VOLUME_ID, volume_id);
    put_u32(header + RECOVERY_LOG_OFF_GENERATION, generation);
    put_u32(header + RECOVERY_LOG_OFF_LOG_LBA, log_lba);
    put_u32(header + RECOVERY_LOG_OFF_LOG_SECTORS, log_sectors);
    put_u32(header + RECOVERY_LOG_OFF_MEDIA_SECTORS, media_sectors);
    put_u16(header + RECOVERY_LOG_OFF_RECORD_COUNT, count);
    for (uint16_t i = 0; i < count; i++) {
        uint8_t *rec = header + RECOVERY_LOG_OFF_RECORDS + (size_t)i * RECOVERY_LOG_RECORD_SIZE;
        put_u32(rec + RECOVERY_LOG_RECORD_OFF_TARGET, target_lba[i]);
        put_u32(rec + RECOVERY_LOG_RECORD_OFF_CRC, data_crc[i]);
    }
    put_u32(header + RECOVERY_LOG_OFF_CRC, recovery_log_crc32(header, RECOVERY_LOG_OFF_CRC));
}

static recovery_log_result_t write_header_sector(const recovery_log_io_t *io, uint32_t log_lba,
                                                 uint8_t state, uint64_t volume_id,
                                                 uint32_t generation, uint32_t log_lba_field,
                                                 uint32_t log_sectors, uint16_t count,
                                                 const uint32_t *target_lba,
                                                 const uint32_t *data_crc) {
    uint8_t header[RECOVERY_LOG_SECTOR_SIZE];
    build_header(header, state, volume_id, generation, log_lba_field, log_sectors,
                 io->media_sectors, count, target_lba, data_crc);
    return io->write_sector(io->ctx, log_lba, header) ? RECOVERY_LOG_OK : RECOVERY_LOG_ERR_IO;
}

static recovery_log_result_t validate_payloads(const recovery_log_io_t *io, uint32_t log_lba,
                                               uint16_t count, const uint32_t *data_crc) {
    uint8_t payload[RECOVERY_LOG_SECTOR_SIZE];
    for (uint16_t i = 0; i < count; i++) {
        if (!io->read_sector(io->ctx, log_lba + 1u + i, payload)) return RECOVERY_LOG_ERR_IO;
        if (recovery_log_crc32(payload, sizeof payload) != data_crc[i])
            return RECOVERY_LOG_ERR_CORRUPT;
    }
    return RECOVERY_LOG_OK;
}

typedef struct {
    uint8_t header[RECOVERY_LOG_SECTOR_SIZE];
    uint8_t state;
    uint64_t volume_id;
    uint32_t generation;
    uint32_t log_lba;
    uint32_t log_sectors;
    uint32_t media_sectors;
    uint16_t count;
    uint32_t target_lba[RECOVERY_LOG_MAX_RECORDS];
    uint32_t data_crc[RECOVERY_LOG_MAX_RECORDS];
} parsed_log_t;

static recovery_log_result_t parse_log(const recovery_log_io_t *io, uint32_t log_lba,
                                       uint32_t log_sectors, uint64_t expected_volume,
                                       parsed_log_t *out) {
    if (!readable_geometry(io, log_lba, log_sectors)) return RECOVERY_LOG_ERR_INVALID;
    if (!io->read_sector(io->ctx, log_lba, out->header)) return RECOVERY_LOG_ERR_IO;

    const uint8_t *h = out->header;
    if (memcmp(h + RECOVERY_LOG_OFF_MAGIC, RECOVERY_LOG_MAGIC, RECOVERY_LOG_MAGIC_LEN) != 0)
        return RECOVERY_LOG_ERR_CORRUPT;
    if (get_u16(h + RECOVERY_LOG_OFF_VERSION) != RECOVERY_LOG_VERSION)
        return RECOVERY_LOG_ERR_CORRUPT;
    if (get_u32(h + RECOVERY_LOG_OFF_CRC) != recovery_log_crc32(h, RECOVERY_LOG_OFF_CRC))
        return RECOVERY_LOG_ERR_CORRUPT;

    out->state = h[RECOVERY_LOG_OFF_STATE];
    if (out->state > RECOVERY_LOG_STATE_COMMITTED) return RECOVERY_LOG_ERR_CORRUPT;
    if (h[RECOVERY_LOG_OFF_STATE + 1] != 0) return RECOVERY_LOG_ERR_CORRUPT;
    out->volume_id = get_u64(h + RECOVERY_LOG_OFF_VOLUME_ID);
    out->generation = get_u32(h + RECOVERY_LOG_OFF_GENERATION);
    out->log_lba = get_u32(h + RECOVERY_LOG_OFF_LOG_LBA);
    out->log_sectors = get_u32(h + RECOVERY_LOG_OFF_LOG_SECTORS);
    out->media_sectors = get_u32(h + RECOVERY_LOG_OFF_MEDIA_SECTORS);
    out->count = get_u16(h + RECOVERY_LOG_OFF_RECORD_COUNT);

    if (out->log_lba != log_lba || out->log_sectors != log_sectors ||
        out->media_sectors != io->media_sectors)
        return RECOVERY_LOG_ERR_CORRUPT;
    if (get_u16(h + RECOVERY_LOG_OFF_RECORD_COUNT + 2) != 0) return RECOVERY_LOG_ERR_CORRUPT;
    if (out->volume_id != expected_volume) return RECOVERY_LOG_ERR_STALE;

    if (out->state == RECOVERY_LOG_STATE_CLEAR) {
        if (out->count != 0) return RECOVERY_LOG_ERR_CORRUPT;
        return RECOVERY_LOG_OK;
    }

    uint16_t capacity = log_capacity(log_sectors);
    if (out->count == 0 || out->count > capacity) return RECOVERY_LOG_ERR_CORRUPT;
    for (uint16_t i = 0; i < out->count; i++) {
        const uint8_t *rec = h + RECOVERY_LOG_OFF_RECORDS + (size_t)i * RECOVERY_LOG_RECORD_SIZE;
        uint32_t target = get_u32(rec + RECOVERY_LOG_RECORD_OFF_TARGET);
        uint32_t crc = get_u32(rec + RECOVERY_LOG_RECORD_OFF_CRC);
        if (get_u32(rec + RECOVERY_LOG_RECORD_OFF_RESERVED) != 0) return RECOVERY_LOG_ERR_CORRUPT;
        if (target >= io->media_sectors) return RECOVERY_LOG_ERR_CORRUPT;
        if (lba_in_log(target, log_lba, log_sectors)) return RECOVERY_LOG_ERR_CORRUPT;
        for (uint16_t j = 0; j < i; j++)
            if (out->target_lba[j] == target) return RECOVERY_LOG_ERR_CORRUPT;
        out->target_lba[i] = target;
        out->data_crc[i] = crc;
    }

    return validate_payloads(io, log_lba, out->count, out->data_crc);
}

recovery_log_result_t recovery_log_inspect(const recovery_log_io_t *io, uint32_t log_lba,
                                           uint32_t log_sectors, uint64_t volume_id,
                                           recovery_log_info_t *info) {
    if (!info) return RECOVERY_LOG_ERR_INVALID;
    *info = (recovery_log_info_t){.state = UINT8_MAX};
    parsed_log_t parsed;
    recovery_log_result_t result = parse_log(io, log_lba, log_sectors, volume_id, &parsed);
    if (result == RECOVERY_LOG_OK) {
        info->state = parsed.state;
        info->count = parsed.count;
        info->generation = parsed.generation;
    }
    return result;
}

recovery_log_result_t recovery_log_format(const recovery_log_io_t *io, uint32_t log_lba,
                                          uint32_t log_sectors, uint64_t volume_id) {
    if (!valid_geometry(io, log_lba, log_sectors)) return RECOVERY_LOG_ERR_INVALID;
    return write_header_sector(io, log_lba, RECOVERY_LOG_STATE_CLEAR, volume_id, 0, log_lba,
                               log_sectors, 0, NULL, NULL);
}

recovery_log_result_t recovery_log_begin(recovery_log_t *log, const recovery_log_io_t *io,
                                         uint32_t log_lba, uint32_t log_sectors,
                                         uint64_t volume_id) {
    if (!log || !valid_geometry(io, log_lba, log_sectors)) return RECOVERY_LOG_ERR_INVALID;
    memset(log, 0, sizeof *log);

    parsed_log_t parsed;
    recovery_log_result_t status = parse_log(io, log_lba, log_sectors, volume_id, &parsed);
    if (status != RECOVERY_LOG_OK) return status;
    if (parsed.state != RECOVERY_LOG_STATE_CLEAR) return RECOVERY_LOG_ERR_PENDING;

    log->io = *io;
    log->log_lba = log_lba;
    log->log_sectors = log_sectors;
    log->generation = parsed.generation + 1u;
    log->volume_id = volume_id;
    log->active = true;
    return RECOVERY_LOG_OK;
}

recovery_log_result_t recovery_log_stage(recovery_log_t *log, uint32_t target_lba,
                                         const uint8_t data[RECOVERY_LOG_SECTOR_SIZE]) {
    if (!log || !log->active || log->armed || log->committed || !data)
        return RECOVERY_LOG_ERR_INVALID;
    if (!valid_geometry(&log->io, log->log_lba, log->log_sectors)) return RECOVERY_LOG_ERR_INVALID;
    if (target_lba >= log->io.media_sectors) return RECOVERY_LOG_ERR_INVALID;
    if (lba_in_log(target_lba, log->log_lba, log->log_sectors)) return RECOVERY_LOG_ERR_INVALID;
    for (uint16_t i = 0; i < log->count; i++)
        if (log->target_lba[i] == target_lba) return RECOVERY_LOG_ERR_INVALID;
    if (log->count >= log_capacity(log->log_sectors)) return RECOVERY_LOG_ERR_FULL;

    uint32_t payload_lba = log->log_lba + 1u + log->count;
    if (!log->io.write_sector(log->io.ctx, payload_lba, data)) return RECOVERY_LOG_ERR_IO;
    log->target_lba[log->count] = target_lba;
    log->data_crc[log->count] = recovery_log_crc32(data, RECOVERY_LOG_SECTOR_SIZE);
    log->count++;
    return RECOVERY_LOG_OK;
}

recovery_log_result_t recovery_log_arm(recovery_log_t *log) {
    if (!log || !log->active || log->armed || log->committed || log->count == 0)
        return RECOVERY_LOG_ERR_INVALID;
    recovery_log_result_t status = write_header_sector(
        &log->io, log->log_lba, RECOVERY_LOG_STATE_ACTIVE, log->volume_id, log->generation,
        log->log_lba, log->log_sectors, log->count, log->target_lba, log->data_crc);
    if (status == RECOVERY_LOG_OK) log->armed = true;
    return status;
}

recovery_log_result_t recovery_log_commit(recovery_log_t *log) {
    if (!log || !log->active || !log->armed || log->committed) return RECOVERY_LOG_ERR_INVALID;
    recovery_log_result_t status = write_header_sector(
        &log->io, log->log_lba, RECOVERY_LOG_STATE_COMMITTED, log->volume_id, log->generation,
        log->log_lba, log->log_sectors, log->count, log->target_lba, log->data_crc);
    if (status == RECOVERY_LOG_OK) log->committed = true;
    return status;
}

recovery_log_result_t recovery_log_clear(recovery_log_t *log) {
    if (!log || !log->active || !log->committed) return RECOVERY_LOG_ERR_INVALID;
    recovery_log_result_t status =
        write_header_sector(&log->io, log->log_lba, RECOVERY_LOG_STATE_CLEAR, log->volume_id,
                            log->generation, log->log_lba, log->log_sectors, 0, NULL, NULL);
    if (status == RECOVERY_LOG_OK) {
        log->active = false;
        log->armed = false;
        log->committed = false;
    }
    return status;
}

recovery_log_result_t recovery_log_recover(const recovery_log_io_t *io, uint32_t log_lba,
                                           uint32_t log_sectors, uint64_t volume_id,
                                           recovery_log_report_t *report) {
    if (report) memset(report, 0, sizeof *report);
    if (!valid_geometry(io, log_lba, log_sectors)) return RECOVERY_LOG_ERR_INVALID;

    parsed_log_t parsed;
    recovery_log_result_t status = parse_log(io, log_lba, log_sectors, volume_id, &parsed);
    if (status != RECOVERY_LOG_OK) return status;
    if (report) report->generation = parsed.generation;

    if (parsed.state == RECOVERY_LOG_STATE_CLEAR) return RECOVERY_LOG_CLEAN;

    if (parsed.state == RECOVERY_LOG_STATE_ACTIVE) {
        uint8_t payload[RECOVERY_LOG_SECTOR_SIZE];
        for (uint16_t i = 0; i < parsed.count; i++) {
            if (!io->read_sector(io->ctx, log_lba + 1u + i, payload)) return RECOVERY_LOG_ERR_IO;
            if (recovery_log_crc32(payload, sizeof payload) != parsed.data_crc[i])
                return RECOVERY_LOG_ERR_CORRUPT;
            if (!io->write_sector(io->ctx, parsed.target_lba[i], payload)) {
                if (report) {
                    report->target_writes = i;
                    report->writes = i;
                }
                return RECOVERY_LOG_ERR_IO;
            }
            if (report) {
                report->target_writes = (uint32_t)i + 1u;
                report->writes = (uint32_t)i + 1u;
            }
        }
        status = write_header_sector(io, log_lba, RECOVERY_LOG_STATE_CLEAR, parsed.volume_id,
                                     parsed.generation, parsed.log_lba, parsed.log_sectors, 0, NULL,
                                     NULL);
        if (status != RECOVERY_LOG_OK) return status;
        if (report) {
            report->records_applied = parsed.count;
            report->header_writes = 1;
            report->writes++;
        }
        return RECOVERY_LOG_ROLLED_BACK;
    }

    status =
        write_header_sector(io, log_lba, RECOVERY_LOG_STATE_CLEAR, parsed.volume_id,
                            parsed.generation, parsed.log_lba, parsed.log_sectors, 0, NULL, NULL);
    if (status != RECOVERY_LOG_OK) return status;
    if (report) {
        report->header_writes = 1;
        report->writes = 1;
    }
    return RECOVERY_LOG_KEPT_COMMITTED;
}

const char *recovery_log_result_str(recovery_log_result_t result) {
    switch (result) {
    case RECOVERY_LOG_OK:
        return "OK";
    case RECOVERY_LOG_CLEAN:
        return "clean";
    case RECOVERY_LOG_ROLLED_BACK:
        return "rolled back";
    case RECOVERY_LOG_KEPT_COMMITTED:
        return "kept committed";
    case RECOVERY_LOG_ERR_INVALID:
        return "invalid geometry or request";
    case RECOVERY_LOG_ERR_IO:
        return "I/O error";
    case RECOVERY_LOG_ERR_FULL:
        return "recovery log full";
    case RECOVERY_LOG_ERR_STALE:
        return "stale volume identity";
    case RECOVERY_LOG_ERR_CORRUPT:
        return "corrupt recovery log";
    case RECOVERY_LOG_ERR_PENDING:
        return "pending recovery log";
    default:
        return "unknown recovery log error";
    }
}
