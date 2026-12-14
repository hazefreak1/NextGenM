/* Script values on the wire (arguments of script events), same format as
 * protocol/src/value.rs: an array of tagged values. */
#ifndef NGM_VALUE_H
#define NGM_VALUE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum ngm_value_tag {
    NGM_VAL_NIL = 0,
    NGM_VAL_FALSE = 1,
    NGM_VAL_TRUE = 2,
    NGM_VAL_INT = 3,
    NGM_VAL_NUM = 4,
    NGM_VAL_STR = 5,
    NGM_VAL_ARRAY = 6,
    NGM_VAL_MAP = 7
};

/* Reading event arguments, one top-level value after the other. */
typedef struct ngm_args {
    const uint8_t *buf;
    size_t len, pos;
    int count, index; /* number of arguments, next one */
    int err;
} ngm_args;

/* Returns the number of arguments (0 for an empty block), < 0 if malformed. */
int ngm_args_open(ngm_args *a, const uint8_t *buf, size_t len);
/* Type of the next argument (enum ngm_value_tag), or -1 at the end. */
int ngm_args_peek(const ngm_args *a);
/* Next argument as a number (ints and numbers; strings with a number are
   parsed). Returns 0 on success, < 0 if it is something else (then skipped). */
int ngm_args_number(ngm_args *a, double *out);
/* Next argument as text (strings; numbers are formatted). */
int ngm_args_string(ngm_args *a, char *out, size_t cap);
/* Skips the next argument (any type, nested ones too). */
int ngm_args_skip(ngm_args *a);

/* Writing event arguments. */
typedef struct ngm_args_writer {
    uint8_t *buf;
    size_t cap, pos;
    int count;
    int err;
} ngm_args_writer;

void ngm_args_begin(ngm_args_writer *w, uint8_t *buf, size_t cap);
void ngm_args_add_nil(ngm_args_writer *w);
void ngm_args_add_bool(ngm_args_writer *w, int v);
void ngm_args_add_number(ngm_args_writer *w, double v); /* whole numbers as integers */
void ngm_args_add_string(ngm_args_writer *w, const char *s);
/* Returns the encoded length, or < 0. */
int ngm_args_end(ngm_args_writer *w);

#ifdef __cplusplus
}
#endif
#endif
