#ifndef BB3P_DIB_FIELDS_H
#define BB3P_DIB_FIELDS_H

/*
    Definitions of the custom fields of a DIB module, used by the code EEZ
    Studio generates from the module project (dib_fields.h, dib_fields.c) and
    by the module runtime bb3p-dib-link.h, which describes the fields.
*/

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "bb3p-dib-module.h"

#define BB3P_FIELD_HEADER_SIZE (sizeof(uint16_t) + sizeof(uint32_t))

// field types, the same values as the valueType in the module metadata
#define BB3P_FIELD_TYPE_BOOL   2
#define BB3P_FIELD_TYPE_INT8   3
#define BB3P_FIELD_TYPE_UINT8  4
#define BB3P_FIELD_TYPE_INT16  5
#define BB3P_FIELD_TYPE_UINT16 6
#define BB3P_FIELD_TYPE_INT32  7
#define BB3P_FIELD_TYPE_UINT32 8
#define BB3P_FIELD_TYPE_INT64  9
#define BB3P_FIELD_TYPE_UINT64 10
#define BB3P_FIELD_TYPE_FLOAT  11
#define BB3P_FIELD_TYPE_DOUBLE 12

// field directions, as in the module metadata
#define BB3P_FIELD_DIRECTION_INPUT        0 // BB3+ sets it
#define BB3P_FIELD_DIRECTION_OUTPUT       1 // the module sets it
#define BB3P_FIELD_DIRECTION_INPUT_OUTPUT 2 // both

// bb3p_field_def_t flags
#define BB3P_FIELD_FLAG_PERSISTENT (1U << 0) // saved in the BB3+ profiles
#define BB3P_FIELD_FLAG_SAMPLED    (1U << 1) // streamed, see bb3p-field-stream.h
#define BB3P_FIELD_FLAG_HAS_MIN    (1U << 2)
#define BB3P_FIELD_FLAG_HAS_MAX    (1U << 3)

// value of a field, the member of its type
typedef union {
    bool b;
    int8_t i8;
    uint8_t u8;
    int16_t i16;
    uint16_t u16;
    int32_t i32;
    uint32_t u32;
    int64_t i64;
    uint64_t u64;
    float f;
    double d;
} bb3p_field_value_t;

// definition of a field (dib_field_defs, generated)
typedef struct {
    uint8_t type;      // BB3P_FIELD_TYPE_...
    uint8_t direction; // BB3P_FIELD_DIRECTION_...
    uint8_t flags;     // BB3P_FIELD_FLAG_...
    uint8_t size;      // bytes, of the type
    uint16_t offset;   // of the member in dib_fields_t
    // an output field is compared with the value sent at most every
    // update_period_ms, 0: for every frame
    uint16_t update_period_ms;
    // range of an input field (BB3P_FIELD_FLAG_HAS_MIN, _MAX)
    bb3p_field_value_t min;
    bb3p_field_value_t max;
} bb3p_field_def_t;

#endif // BB3P_DIB_FIELDS_H
