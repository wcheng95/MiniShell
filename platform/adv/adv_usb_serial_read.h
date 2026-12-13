#pragma once
#include <errno.h>
#include <stdio.h>
#include <stdint.h>
#include "minishell/api.h"

/* The shell and foreground task share the same unbuffered Newlib stream. */
static mini_result_t adv_usb_serial_read_one(FILE *stream, uint8_t *out)
{
    errno = 0;
    int ch = fgetc(stream);
    if (ch != EOF) { *out = (uint8_t)ch; return MINI_OK; }
    int read_errno = errno;
    clearerr(stream);
    return read_errno == EAGAIN || read_errno == EWOULDBLOCK ? MINI_ERR_TIMEOUT : MINI_ERR_IO;
}
