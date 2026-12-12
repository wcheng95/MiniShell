#include <string.h>

#include "services_internal.h"

#define MINI_DIGITAL_IO_MAX_OPEN 16u

typedef struct {
    bool open;
    mini_digital_io_t public_handle;
    minishell_backend_digital_t backend_handle;
    uint32_t line_id;
    uint32_t mode;
} digital_line_state_t;

static bool s_available;
static mini_digital_io_api_t s_api;
static digital_line_state_t s_lines[MINI_DIGITAL_IO_MAX_OPEN];
static mini_digital_io_t s_next_handle = 1u;

static uint64_t mode_capability(uint32_t mode)
{
    switch (mode) {
    case MINI_DIGITAL_IO_MODE_INPUT:
        return MINI_DIGITAL_IO_CAP_INPUT;
    case MINI_DIGITAL_IO_MODE_INPUT_PULLUP:
        return MINI_DIGITAL_IO_CAP_INPUT_PULLUP;
    case MINI_DIGITAL_IO_MODE_OUTPUT:
        return MINI_DIGITAL_IO_CAP_OUTPUT;
    case MINI_DIGITAL_IO_MODE_OUTPUT_OPEN_DRAIN:
        return MINI_DIGITAL_IO_CAP_OUTPUT_OPEN_DRAIN;
    default:
        return 0u;
    }
}

static bool mode_is_output(uint32_t mode)
{
    return mode == MINI_DIGITAL_IO_MODE_OUTPUT ||
           mode == MINI_DIGITAL_IO_MODE_OUTPUT_OPEN_DRAIN;
}

static digital_line_state_t *find_handle(mini_digital_io_t handle)
{
    if (handle == MINI_DIGITAL_IO_INVALID) return NULL;
    for (size_t i = 0u; i < MINI_DIGITAL_IO_MAX_OPEN; ++i) {
        if (s_lines[i].open && s_lines[i].public_handle == handle) return &s_lines[i];
    }
    return NULL;
}

bool minishell_digital_line_is_open(uint32_t line_id)
{
    for (size_t i = 0u; i < MINI_DIGITAL_IO_MAX_OPEN; ++i) {
        if (s_lines[i].open && s_lines[i].line_id == line_id) return true;
    }
    return false;
}

static digital_line_state_t *find_free_slot(void)
{
    for (size_t i = 0u; i < MINI_DIGITAL_IO_MAX_OPEN; ++i) {
        if (!s_lines[i].open) return &s_lines[i];
    }
    return NULL;
}

static mini_digital_io_t allocate_public_handle(void)
{
    for (;;) {
        mini_digital_io_t handle = s_next_handle++;
        if (s_next_handle == MINI_DIGITAL_IO_INVALID) s_next_handle = 1u;
        if (handle == MINI_DIGITAL_IO_INVALID) continue;
        if (find_handle(handle) == NULL) return handle;
    }
}

static mini_result_t digital_open(const mini_digital_io_config_t *config,
                                  mini_digital_io_t *out_line)
{
    const minishell_services_port_t *port = minishell_services_port();
    const uint32_t required_size = MINI_FIELD_END(mini_digital_io_config_t, initial_level);

    if (out_line == NULL) return MINI_ERR_INVALID;
    *out_line = MINI_DIGITAL_IO_INVALID;
    if (config == NULL || config->struct_size < required_size || config->initial_level > 1u) {
        return MINI_ERR_INVALID;
    }

    uint64_t capability = mode_capability(config->mode);
    if (capability == 0u) return MINI_ERR_INVALID;
    if ((s_api.capabilities & capability) == 0u) return MINI_ERR_UNSUPPORTED;
    if (minishell_digital_line_is_open(config->line_id) || minishell_pwm_line_is_open(config->line_id) || minishell_adc_line_is_open(config->line_id)) return MINI_ERR_EXISTS;

    digital_line_state_t *slot = find_free_slot();
    if (slot == NULL) return MINI_ERR_TOO_MANY_OPEN;

    minishell_backend_digital_t backend = MINISHELL_BACKEND_DIGITAL_INVALID;
    mini_result_t result = port->digital_io_open(port->ctx, config->line_id,
                                                  config->mode, config->initial_level,
                                                  &backend);
    if (result != MINI_OK) return result;
    if (backend == MINISHELL_BACKEND_DIGITAL_INVALID) return MINI_ERR_IO;

    memset(slot, 0, sizeof(*slot));
    slot->open = true;
    slot->public_handle = allocate_public_handle();
    slot->backend_handle = backend;
    slot->line_id = config->line_id;
    slot->mode = config->mode;
    *out_line = slot->public_handle;
    return MINI_OK;
}

static mini_result_t digital_read(mini_digital_io_t line, uint32_t *out_level)
{
    const minishell_services_port_t *port = minishell_services_port();
    digital_line_state_t *state = find_handle(line);
    if (state == NULL) return MINI_ERR_BAD_HANDLE;
    if (out_level == NULL) return MINI_ERR_INVALID;
    *out_level = 0u;

    mini_result_t result = port->digital_io_read(port->ctx, state->backend_handle,
                                                  out_level);
    if (result == MINI_OK && *out_level > 1u) {
        *out_level = 0u;
        return MINI_ERR_IO;
    }
    return result;
}

static mini_result_t digital_write(mini_digital_io_t line, uint32_t level)
{
    const minishell_services_port_t *port = minishell_services_port();
    digital_line_state_t *state = find_handle(line);
    if (state == NULL) return MINI_ERR_BAD_HANDLE;
    if (level > 1u) return MINI_ERR_INVALID;
    if (!mode_is_output(state->mode)) return MINI_ERR_ACCESS;
    return port->digital_io_write(port->ctx, state->backend_handle, level);
}

static mini_result_t digital_close(mini_digital_io_t line)
{
    const minishell_services_port_t *port = minishell_services_port();
    digital_line_state_t *state = find_handle(line);
    if (state == NULL) return MINI_ERR_BAD_HANDLE;

    mini_result_t result = port->digital_io_close(port->ctx, state->backend_handle);
    if (result == MINI_OK) memset(state, 0, sizeof(*state));
    return result;
}

void minishell_digital_io_service_configure(void)
{
    const minishell_services_port_t *port = minishell_services_port();
    memset(s_lines, 0, sizeof(s_lines));
    memset(&s_api, 0, sizeof(s_api));

    s_api.struct_size = sizeof(s_api);
    s_api.capabilities = port->digital_io_capabilities &
                         (MINI_DIGITAL_IO_CAP_INPUT |
                          MINI_DIGITAL_IO_CAP_INPUT_PULLUP |
                          MINI_DIGITAL_IO_CAP_OUTPUT |
                          MINI_DIGITAL_IO_CAP_OUTPUT_OPEN_DRAIN);
    s_api.open = digital_open;
    s_api.read = digital_read;
    s_api.write = digital_write;
    s_api.close = digital_close;

    s_available = s_api.capabilities != 0u &&
                  port->digital_io_open != NULL &&
                  port->digital_io_read != NULL &&
                  port->digital_io_write != NULL &&
                  port->digital_io_close != NULL;
    if (!s_available) s_api.capabilities = 0u;
}

void minishell_digital_io_service_app_begin(void)
{
    /* Lines are app-owned. A previous app is cleaned at app_end(). */
}

void minishell_digital_io_service_app_end(void)
{
    const minishell_services_port_t *port = minishell_services_port();
    for (size_t i = 0u; i < MINI_DIGITAL_IO_MAX_OPEN; ++i) {
        if (!s_lines[i].open) continue;
        if (port->digital_io_close != NULL) {
            (void)port->digital_io_close(port->ctx, s_lines[i].backend_handle);
        }
        memset(&s_lines[i], 0, sizeof(s_lines[i]));
    }
}

bool minishell_digital_io_service_available(void) { return s_available; }
const mini_digital_io_api_t *minishell_digital_io_service_api(void) { return &s_api; }

/* PWM and Digital I/O share the same foreground GPIO namespace. */
static mini_pwm_t pwm_handle;
static mini_pwm_t pwm_next = 1u;
static uint32_t pwm_line, pwm_max;
static bool pwm_available;
static mini_result_t pwm_open(const mini_pwm_config_t *c, mini_pwm_t *out, uint32_t *actual)
{
    const minishell_services_port_t *p = minishell_services_port();
    if (!out || !actual) return MINI_ERR_INVALID;
    *out = MINI_PWM_INVALID; *actual = 0;
    if (!c || c->struct_size < MINI_FIELD_END(mini_pwm_config_t, resolution_bits) ||
        !c->frequency_hz || !c->resolution_bits || c->resolution_bits > 31u)
        return MINI_ERR_INVALID;
    if (pwm_handle) return MINI_ERR_TOO_MANY_OPEN;
    if (minishell_digital_line_is_open(c->line_id) || minishell_adc_line_is_open(c->line_id)) return MINI_ERR_EXISTS;
    mini_result_t r = p->pwm_open(p->ctx, c->line_id, c->frequency_hz,
                                  c->resolution_bits, actual);
    if (r != MINI_OK) return r;
    if (!*actual) { (void)p->pwm_close(p->ctx); return MINI_ERR_IO; }
    pwm_line = c->line_id; pwm_max = (1u << c->resolution_bits) - 1u;
    pwm_handle = pwm_next++;
    if (!pwm_next) pwm_next = 1u;
    *out = pwm_handle;
    return MINI_OK;
}
static mini_result_t pwm_set_duty(mini_pwm_t h, uint32_t duty)
{
    const minishell_services_port_t *p = minishell_services_port();
    if (!h || h != pwm_handle) return MINI_ERR_BAD_HANDLE;
    if (duty > pwm_max) return MINI_ERR_INVALID;
    return p->pwm_set_duty(p->ctx, duty);
}
static mini_result_t pwm_close(mini_pwm_t h)
{
    const minishell_services_port_t *p = minishell_services_port();
    if (!h || h != pwm_handle) return MINI_ERR_BAD_HANDLE;
    pwm_handle = MINI_PWM_INVALID;
    return p->pwm_close(p->ctx);
}
static const mini_pwm_api_t pwm_api = {
    .struct_size = sizeof(pwm_api), .capabilities = MINI_PWM_CAP_OUTPUT,
    .open = pwm_open, .set_duty = pwm_set_duty, .close = pwm_close
};
bool minishell_pwm_line_is_open(uint32_t line) { return pwm_handle && pwm_line == line; }
bool minishell_pwm_service_available(void) { return pwm_available; }
const mini_pwm_api_t *minishell_pwm_service_api(void) { return &pwm_api; }
void minishell_pwm_service_configure(void)
{
    const minishell_services_port_t *p = minishell_services_port();
    pwm_handle = MINI_PWM_INVALID;
    pwm_available = p->pwm_open && p->pwm_set_duty && p->pwm_close;
}
void minishell_pwm_service_app_end(void)
{
    if (pwm_handle) (void)pwm_close(pwm_handle);
}

#define MINI_ADC_MAX_OPEN 2u
typedef struct { mini_adc_t handle; uint32_t line; } adc_state_t;
static adc_state_t adc_states[MINI_ADC_MAX_OPEN];
static mini_adc_t adc_next = 1u;
static bool adc_available;
static adc_state_t *adc_find(mini_adc_t h)
{
    for (size_t i = 0; i < MINI_ADC_MAX_OPEN; ++i)
        if (h && adc_states[i].handle == h) return &adc_states[i];
    return NULL;
}
bool minishell_adc_line_is_open(uint32_t line)
{
    for (size_t i = 0; i < MINI_ADC_MAX_OPEN; ++i)
        if (adc_states[i].handle && adc_states[i].line == line) return true;
    return false;
}
static mini_result_t adc_open(const mini_adc_config_t *c, mini_adc_t *out)
{
    if (!out) return MINI_ERR_INVALID;
    *out = MINI_ADC_INVALID;
    if (!c || c->struct_size < MINI_FIELD_END(mini_adc_config_t, line_id)) return MINI_ERR_INVALID;
    if (minishell_adc_line_is_open(c->line_id) || minishell_pwm_line_is_open(c->line_id) ||
        minishell_digital_line_is_open(c->line_id)) return MINI_ERR_EXISTS;
    adc_state_t *slot = NULL;
    for (size_t i = 0; i < MINI_ADC_MAX_OPEN; ++i)
        if (!adc_states[i].handle) { slot = &adc_states[i]; break; }
    if (!slot) return MINI_ERR_TOO_MANY_OPEN;
    const minishell_services_port_t *p = minishell_services_port();
    mini_result_t r = p->adc_open(p->ctx, c->line_id);
    if (r != MINI_OK) return r;
    while (!adc_next || adc_find(adc_next)) ++adc_next;
    slot->handle = adc_next++; slot->line = c->line_id; *out = slot->handle;
    return MINI_OK;
}
static mini_result_t adc_read(mini_adc_t h, mini_adc_sample_t *out)
{
    adc_state_t *s = adc_find(h);
    if (!s) return MINI_ERR_BAD_HANDLE;
    if (!out || out->struct_size < MINI_FIELD_END(mini_adc_sample_t, millivolts_valid)) return MINI_ERR_INVALID;
    uint32_t raw = 0, mv = 0, valid = 0;
    const minishell_services_port_t *p = minishell_services_port();
    mini_result_t r = p->adc_read(p->ctx, s->line, &raw, &mv, &valid);
    if (r != MINI_OK) return r;
    if (raw > 4095u || valid > 1u) return MINI_ERR_IO;
    out->raw = raw; out->millivolts = valid ? mv : 0; out->millivolts_valid = valid;
    return MINI_OK;
}
static mini_result_t adc_close(mini_adc_t h)
{
    adc_state_t *s = adc_find(h);
    if (!s) return MINI_ERR_BAD_HANDLE;
    const minishell_services_port_t *p = minishell_services_port();
    uint32_t line = s->line; s->handle = MINI_ADC_INVALID;
    return p->adc_close(p->ctx, line);
}
static const mini_adc_api_t adc_api = { .struct_size = sizeof(adc_api),
    .capabilities = MINI_ADC_CAP_READ, .open = adc_open, .read = adc_read, .close = adc_close };
bool minishell_adc_service_available(void) { return adc_available; }
const mini_adc_api_t *minishell_adc_service_api(void) { return &adc_api; }
void minishell_adc_service_configure(void)
{
    const minishell_services_port_t *p = minishell_services_port();
    memset(adc_states, 0, sizeof(adc_states));
    adc_available = p->adc_open && p->adc_read && p->adc_close;
}
void minishell_adc_service_app_end(void)
{
    for (size_t i = 0; i < MINI_ADC_MAX_OPEN; ++i)
        if (adc_states[i].handle) (void)adc_close(adc_states[i].handle);
}
