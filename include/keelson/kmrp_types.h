/* Keelson KMRP — on-wire and in-memory record types. */
#ifndef KEELSON_KMRP_TYPES_H
#define KEELSON_KMRP_TYPES_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define KMRP_MAGIC_0 'K'
#define KMRP_MAGIC_1 'M'
#define KMRP_MAGIC_2 'R'
#define KMRP_MAGIC_3 'P'

#define KMRP_VERSION_LEGACY 1u
#define KMRP_VERSION_CURRENT 2u
#define KMRP_VERSION_MIN_SUPPORTED 1u
#define KMRP_VERSION_MAX_SUPPORTED 2u

#define KMRP_TAG_STRT 0x53545254u /* 'STRT' */
#define KMRP_TAG_ACFT 0x41434654u /* 'ACFT' */
#define KMRP_TAG_WLOG 0x574c4f47u /* 'WLOG' */
#define KMRP_TAG_FCOD 0x46434f44u /* 'FCOD' */
#define KMRP_TAG_PART 0x50415254u /* 'PART' */
#define KMRP_TAG_XRIF 0x58524946u /* 'XRIF' */
#define KMRP_TAG_SENS 0x53454e53u /* 'SENS' */
#define KMRP_TAG_META 0x4d455441u /* 'META' */
#define KMRP_TAG_IDX1 0x49445831u /* 'IDX1' */
#define KMRP_TAG_EXTN 0x4558544eu /* 'EXTN' */
#define KMRP_TAG_FOOT 0x464f4f54u /* 'FOOT' */

#define KMRP_MAX_SECTIONS       64u
#define KMRP_MAX_STRINGS        8192u
#define KMRP_MAX_WORKLOG        4096u
#define KMRP_MAX_FAULTS         2048u
#define KMRP_MAX_PARTS          2048u
#define KMRP_MAX_XREFS          8192u
#define KMRP_MAX_SENSORS        512u
#define KMRP_MAX_SAMPLE_BYTES   (256u * 1024u)
#define KMRP_HEADER_SIZE        48u
#define KMRP_SECT_ENT_SIZE      24u
#define KMRP_FOOTER_SIZE        32u

typedef enum kmrp_endian {
    KMRP_ENDIAN_LE = 1,
    KMRP_ENDIAN_BE = 2
} kmrp_endian;

typedef enum kmrp_rec_kind {
    KMRP_REC_NONE = 0,
    KMRP_REC_STRING = 1,
    KMRP_REC_AIRCRAFT = 2,
    KMRP_REC_WORKLOG = 3,
    KMRP_REC_FAULT = 4,
    KMRP_REC_PART = 5,
    KMRP_REC_XREF = 6,
    KMRP_REC_SENSOR = 7,
    KMRP_REC_META = 8,
    KMRP_REC_INDEX = 9,
    KMRP_REC_EXT = 10
} kmrp_rec_kind;

typedef enum kmrp_xref_kind {
    KMRP_XREF_WORK_FAULT = 1,
    KMRP_XREF_WORK_PART = 2,
    KMRP_XREF_FAULT_PART = 3,
    KMRP_XREF_SENSOR_WORK = 4,
    KMRP_XREF_EXT_LINK = 5
} kmrp_xref_kind;

#pragma pack(push, 1)
typedef struct kmrp_file_header {
    uint8_t  magic[4];
    uint16_t version;
    uint16_t endian_marker; /* 0xFFFE LE host write, 0xFEFF BE */
    uint32_t flags;
    uint32_t header_crc;
    uint32_t section_count;
    uint32_t section_off;
    uint64_t package_id;
    uint32_t created_utc;
    uint32_t reserved0;
    uint32_t reserved1;
} kmrp_file_header;

typedef struct kmrp_sect_ent {
    uint32_t tag;
    uint32_t flags;
    uint32_t offset;
    uint32_t length;
    uint32_t record_count;
    uint32_t crc32;
} kmrp_sect_ent;

typedef struct kmrp_footer {
    uint32_t tag; /* FOOT */
    uint32_t flags;
    uint32_t body_crc;
    uint32_t section_crc;
    uint64_t package_id;
    uint32_t total_bytes;
    uint32_t reserved;
} kmrp_footer;
#pragma pack(pop)

typedef struct kmrp_aircraft {
    uint32_t tail_str;
    uint32_t type_str;
    uint32_t serial_str;
    uint32_t operator_str;
    uint16_t ata_chapter;
    uint16_t fleet_code;
    uint32_t hours_airframe;
    uint32_t cycles;
    uint32_t last_mx_utc;
    uint32_t flags;
} kmrp_aircraft;

typedef struct kmrp_worklog {
    uint32_t id;
    uint32_t station_str;
    uint32_t tech_str;
    uint32_t description_str;
    uint32_t ata_ref;
    uint32_t opened_utc;
    uint32_t closed_utc;
    uint16_t status;
    uint16_t severity;
    uint32_t hours_spent_x100;
    uint32_t flags;
    uint32_t ext_payload_off;
    uint32_t ext_payload_len;
} kmrp_worklog;

typedef struct kmrp_fault {
    uint32_t id;
    uint32_t code_str;
    uint32_t message_str;
    uint32_t system_str;
    uint32_t raised_utc;
    uint16_t class_code;
    uint16_t phase;
    uint32_t correlated_work;
    uint32_t flags;
} kmrp_fault;

typedef struct kmrp_part {
    uint32_t id;
    uint32_t part_no_str;
    uint32_t serial_str;
    uint32_t lot_str;
    uint32_t vendor_str;
    uint32_t qty_x100;
    uint16_t unit;
    uint16_t condition;
    uint32_t installed_utc;
    uint32_t flags;
} kmrp_part;

typedef struct kmrp_xref {
    uint32_t id;
    uint16_t kind;
    uint16_t flags;
    uint32_t left_id;
    uint32_t right_id;
    uint32_t note_str;
    uint32_t strength;
} kmrp_xref;

typedef struct kmrp_sensor_hdr {
    uint32_t id;
    uint32_t channel_str;
    uint32_t unit_str;
    uint32_t sample_count;
    uint32_t sample_bytes;
    uint32_t captured_utc;
    uint16_t sample_format; /* 1=i16, 2=f32, 3=packed */
    uint16_t flags;
    uint32_t work_link;
} kmrp_sensor_hdr;

typedef struct kmrp_meta {
    uint32_t facility_str;
    uint32_t tool_str;
    uint32_t inspector_str;
    uint32_t notes_str;
    uint32_t schema_rev;
    uint32_t flags;
    uint64_t source_package;
} kmrp_meta;

typedef struct kmrp_index_ent {
    uint32_t kind;
    uint32_t id;
    uint32_t section_tag;
    uint32_t record_off;
    uint32_t aux;
} kmrp_index_ent;

typedef struct kmrp_ext_rec {
    uint32_t id;
    uint32_t type_str;
    uint32_t payload_off;
    uint32_t payload_len;
    uint32_t parent_kind;
    uint32_t parent_id;
    uint32_t flags;
} kmrp_ext_rec;

/* Stable handle into session slab storage. */
typedef struct kmrp_handle {
    uint32_t slot;
    uint32_t generation;
} kmrp_handle;

#define KMRP_HANDLE_NONE ((kmrp_handle){0u, 0u})

typedef struct kmrp_rec_view {
    kmrp_rec_kind kind;
    uint32_t      id;
    uint32_t      generation; /* slab generation observed at bind */
    const void   *data;       /* borrowed; tied to slab generation */
    size_t        size;
    kmrp_handle   handle;
} kmrp_rec_view;

#ifdef __cplusplus
}
#endif

#endif /* KEELSON_KMRP_TYPES_H */
