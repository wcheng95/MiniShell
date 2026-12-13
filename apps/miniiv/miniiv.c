#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "minishell/api.h"
#define FIELD_END(t,f) (offsetof(t,f)+sizeof(((t *)0)->f))
#define IDLE_US 5000000u
#define LINE_CAP 96u
#define SAMPLE_COUNT 100u

typedef enum { CMD_BAD, CMD_HELLO, CMD_SET, CMD_READ, CMD_STOP, CMD_QUIT } command_kind_t;
typedef struct { uint32_t id, code; command_kind_t kind; } command_t;
static int decimal(const char **p, uint32_t *value)
{
    uint32_t n=0; const char *s=*p;
    if (*s<'0' || *s>'9') return 0;
    do { uint32_t d=(uint32_t)(*s++-'0'); if (n>(UINT32_MAX-d)/10u) return 0; n=n*10u+d; }
    while (*s>='0' && *s<='9');
    *p=s; *value=n; return 1;
}
static command_t parse_command(const char *s)
{
    command_t c={0,0,CMD_BAD};
    if (!decimal(&s,&c.id)) { c.id=0; return c; }
    if (*s++!=' ') return c;
    if (!strcmp(s,"HELLO")) c.kind=CMD_HELLO;
    else if (!strcmp(s,"READ")) c.kind=CMD_READ;
    else if (!strcmp(s,"STOP")) c.kind=CMD_STOP;
    else if (!strcmp(s,"QUIT")) c.kind=CMD_QUIT;
    else if (s[0]=='S' && s[1]=='E' && s[2]=='T' && s[3]==' ') {
        s+=4; if (decimal(&s,&c.code) && !*s && c.code<=3584u) c.kind=CMD_SET;
    }
    return c;
}
typedef struct { char text[160]; uint32_t len; } line_t;
static void word(line_t *l, const char *s) { while (*s && l->len+1u<sizeof(l->text)) l->text[l->len++]=*s++; }
static void num(line_t *l, uint32_t v)
{
    char b[10]; unsigned n=0; do { b[n++]=(char)('0'+v%10u); v/=10u; } while(v);
    while(n && l->len+1u<sizeof(l->text)) l->text[l->len++]=b[--n];
}
static mini_result_t send_line(const mini_api_t *api, mini_serial_t serial, line_t *line)
{
    word(line,"\n"); uint32_t pos=0; uint64_t start=api->time_location->monotonic_us();
    while(pos<line->len) {
        if (api->time_location->monotonic_us()-start>=1000000u) return MINI_ERR_TIMEOUT;
        uint32_t n=0; mini_result_t r=api->serial->write(serial,line->text+pos,line->len-pos,&n,25);
        if (r==MINI_ERR_TIMEOUT) continue;
        if (r!=MINI_OK || !n || n>line->len-pos) return MINI_ERR_IO;
        pos+=n;
    }
    return MINI_OK;
}
static line_t reply(uint32_t id, const char *tag)
{ line_t l={{0},0}; word(&l,"\nMIV1 "); num(&l,id); word(&l," "); word(&l,tag); return l; }
static int escaped(const mini_api_t *api)
{
    if (!api->input || !(api->input->capabilities & MINI_INPUT_CAP_KEY) || !api->input->key || !api->input->key->read) return 0;
    mini_key_event_t ev={.struct_size=sizeof(ev)};
    return api->input->key->read(&ev,MINI_WAIT_NONE)==MINI_OK && ev.type==MINI_KEY_EVENT_SPECIAL && ev.key==MINI_KEY_ESCAPE;
}
static mini_result_t wait_settle(const mini_api_t *api)
{
    uint64_t start=api->time_location->monotonic_us();
    while (api->time_location->monotonic_us()-start<500000u) {
        if (escaped(api)) return MINI_ERR_NOT_READY;
        mini_result_t r=api->time_location->sleep_ms(10); if (r!=MINI_OK) return r;
    }
    return MINI_OK;
}
typedef struct { uint32_t raw[2], mv[2], valid[2]; } measurements_t;
static mini_result_t measure(const mini_api_t *api, mini_adc_t a, mini_adc_t b, measurements_t *m)
{
    *m=(measurements_t){.valid={1,1}}; mini_adc_t handles[2]={a,b};
    for (unsigned i=0;i<SAMPLE_COUNT;i++) {
        if (escaped(api)) return MINI_ERR_NOT_READY;
        uint64_t start=api->time_location->monotonic_us();
        for (unsigned j=0;j<2;j++) {
            mini_adc_sample_t x={.struct_size=sizeof(x)};
            mini_result_t r=api->adc->read(handles[j],&x);
            if (r!=MINI_OK || x.raw>4095u || x.millivolts_valid>1u) return MINI_ERR_IO;
            m->raw[j]+=x.raw;
            if (!x.millivolts_valid || x.millivolts>UINT32_MAX-m->mv[j]) m->valid[j]=0;
            else m->mv[j]+=x.millivolts;
        }
        if (i+1u<SAMPLE_COUNT) while(api->time_location->monotonic_us()-start<137u) { }
    }
    for (unsigned j=0;j<2;j++) if (!m->valid[j]) m->mv[j]=0;
    return MINI_OK;
}
static int has_services(const mini_api_t *a)
{
    return a && a->api_version==MINISHELL_API_VERSION && a->struct_size>=FIELD_END(mini_api_t,adc) &&
        a->serial && a->serial->struct_size>=FIELD_END(mini_serial_api_t,close) &&
        (a->serial->capabilities&(MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE))==(MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE) &&
        a->serial->open && a->serial->read && a->serial->write && a->serial->close &&
        a->pwm && a->pwm->struct_size>=FIELD_END(mini_pwm_api_t,close) &&
        (a->pwm->capabilities&MINI_PWM_CAP_OUTPUT) && a->pwm->open && a->pwm->set_duty && a->pwm->close &&
        a->adc && a->adc->struct_size>=FIELD_END(mini_adc_api_t,close) &&
        (a->adc->capabilities&MINI_ADC_CAP_READ) && a->adc->open && a->adc->read && a->adc->close &&
        a->time_location && a->time_location->struct_size>=FIELD_END(mini_time_location_api_t,sleep_ms) &&
        a->time_location->monotonic_us && a->time_location->sleep_ms;
}
int main(int argc, char **argv)
{
    (void)argc; (void)argv; const mini_api_t *api=mini_api_get();
    if (!has_services(api)) return 2;
    mini_serial_t serial=MINI_SERIAL_INVALID; mini_pwm_t pwm=MINI_PWM_INVALID;
    mini_adc_t adc6=MINI_ADC_INVALID, adc5=MINI_ADC_INVALID; int result=0;
    uint32_t actual=0, duty=0; const char *failure=NULL; uint32_t failure_id=0;
    mini_pwm_config_t pc={sizeof(pc),4,10000,12};
    mini_adc_config_t ac={sizeof(ac),6};
    if (api->serial->open("usb:jtag",&serial)!=MINI_OK) return 3;
    if (api->pwm->open(&pc,&pwm,&actual)!=MINI_OK || api->adc->open(&ac,&adc6)!=MINI_OK) goto setup_failure;
    ac.line_id=5; if (api->adc->open(&ac,&adc5)!=MINI_OK) goto setup_failure;
    {
        char input[LINE_CAP]; uint32_t len=0; int initial_lf=1, cr_seen=0; uint64_t last=api->time_location->monotonic_us();
        for (;;) {
            if (escaped(api)) { result=4; break; }
            if (api->time_location->monotonic_us()-last>=IDLE_US) { result=4; break; }
            char ch=0; uint32_t n=0; mini_result_t r=api->serial->read(serial,&ch,1,&n,25);
            if (r==MINI_ERR_TIMEOUT) continue;
            if (r!=MINI_OK || n!=1) { result=4; break; }
            if (ch=='\r') {
                if (cr_seen) { input[len]=0; failure_id=parse_command(input).id; failure="line"; result=4; break; }
                cr_seen=1; continue;
            }
            if (cr_seen && ch!='\n') { input[len]=0; failure_id=parse_command(input).id; failure="line"; result=4; break; }
            cr_seen=0;
            if (initial_lf && ch=='\n') { initial_lf=0; continue; }
            initial_lf=0;
            if (ch!='\n') {
                if (len+1u>=sizeof(input) || (unsigned char)ch<32u || (unsigned char)ch>126u) {
                    input[len]=0; command_t partial=parse_command(input);
                    failure_id=partial.id; failure="line"; result=4; break;
                }
                input[len++]=ch; continue;
            }
            input[len]=0; len=0; command_t c=parse_command(input);
            line_t out=reply(c.id,"OK ");
            if (c.kind==CMD_BAD) { failure_id=c.id; failure="command"; result=4; break; }
            if (c.kind==CMD_HELLO) num(&out,1);
            else if (c.kind==CMD_SET) {
                if (api->pwm->set_duty(pwm,c.code)!=MINI_OK || wait_settle(api)!=MINI_OK) {
                    failure_id=c.id; failure="set"; result=4; break;
                }
                duty=c.code; num(&out,duty);
            } else if (c.kind==CMD_READ) {
                measurements_t m; if (measure(api,adc6,adc5,&m)!=MINI_OK) {
                    failure_id=c.id; failure="read"; result=4; break;
                }
                out=reply(c.id,"DATA "); num(&out,duty);
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.raw[j]); }
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.mv[j]); }
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.valid[j]); }
            } else {
                if (api->pwm->set_duty(pwm,0)!=MINI_OK) {
                    failure_id=c.id; failure="stop"; result=4; break;
                }
                duty=0; num(&out,0);
            }
            if (send_line(api,serial,&out)!=MINI_OK) { result=4; break; }
            if (c.kind==CMD_QUIT) break;
            last=api->time_location->monotonic_us();
        }
    }
    goto cleanup;
setup_failure:
    failure="setup"; result=3;
cleanup:
    if (pwm && api->pwm->set_duty(pwm,0)!=MINI_OK) result=5;
    if (failure) { line_t err=reply(failure_id,"ERR "); word(&err,failure); (void)send_line(api,serial,&err); }
    if (adc5 && api->adc->close(adc5)!=MINI_OK) result=5;
    if (adc6 && api->adc->close(adc6)!=MINI_OK) result=5;
    if (pwm && api->pwm->close(pwm)!=MINI_OK) result=5;
    if (result==5 && api->console && api->console->write) api->console->write("miniiv: cleanup failed\n");
    if (api->serial->close(serial)!=MINI_OK) { if(api->console && api->console->write) api->console->write("miniiv: serial close failed\n"); result=5; }
    return result;
}
