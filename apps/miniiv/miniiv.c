#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "minishell/api.h"
#define FIELD_END(t,f) (offsetof(t,f)+sizeof(((t *)0)->f))
#define IDLE_US 5000000u
#define INITIAL_US 60000000u
#define LINE_CAP 96u
#define SAMPLE_COUNT 100u
#define DEFAULT_LIMIT 3584u
#define EXTENDED_LIMIT 4095u
#define EXTENDED_STEP 32u
#define VOLTAGE_LIMIT_SUM 290000u
#define DIFFERENTIAL_LIMIT_SUM 79936u

typedef enum { CMD_BAD, CMD_HELLO, CMD_SET, CMD_READ, CMD_STOP, CMD_QUIT, CMD_EXTEND, CMD_BIAS } command_kind_t;
enum { BIAS_OFF, BIAS_N, BIAS_P };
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
    else if (!strcmp(s,"EXTEND")) c.kind=CMD_EXTEND;
    else if (!strcmp(s,"BIAS OFF")) { c.kind=CMD_BIAS; c.code=BIAS_OFF; }
    else if (!strcmp(s,"BIAS N")) { c.kind=CMD_BIAS; c.code=BIAS_N; }
    else if (!strcmp(s,"BIAS P")) { c.kind=CMD_BIAS; c.code=BIAS_P; }
    else if (s[0]=='S' && s[1]=='E' && s[2]=='T' && s[3]==' ') {
        s+=4; if (decimal(&s,&c.code) && !*s) c.kind=CMD_SET;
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
static void diagnostic(const mini_api_t *api, const char *stage, int32_t result)
{
    if (!api || api->struct_size < FIELD_END(mini_api_t,console)) return;
    line_t line={{0},0}; word(&line,"miniiv: "); word(&line,stage); word(&line," = ");
    if (result<0) { word(&line,"-"); num(&line,0u-(uint32_t)result); }
    else num(&line,(uint32_t)result);
    word(&line,"\n"); line.text[line.len]=0;
    if (api->console && api->console->struct_size>=FIELD_END(mini_console_api_t,write) && api->console->write)
        api->console->write(line.text);
    else if (api->system && api->system->struct_size>=FIELD_END(mini_system_api_t,write) && api->system->write)
        api->system->write(line.text);
}
static void diagnostic_hex32(const mini_api_t *api, const char *stage, uint32_t value)
{
    static const char hex[]="0123456789abcdef";
    if (!api || api->struct_size<FIELD_END(mini_api_t,console)) return;
    line_t line={{0},0}; word(&line,"miniiv: "); word(&line,stage); word(&line," = 0x");
    for (int shift=28; shift>=0; shift-=4) {
        char digit[2]={hex[(value>>(unsigned)shift)&15u],0}; word(&line,digit);
    }
    word(&line,"\n"); line.text[line.len]=0;
    if (api->console && api->console->struct_size>=FIELD_END(mini_console_api_t,write) && api->console->write)
        api->console->write(line.text);
    else if (api->system && api->system->struct_size>=FIELD_END(mini_system_api_t,write) && api->system->write)
        api->system->write(line.text);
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
static mini_result_t measure(const mini_api_t *api, mini_adc_t a, mini_adc_t b, int strict, uint32_t duty, measurements_t *m)
{
    *m=(measurements_t){.valid={1,1}}; mini_adc_t handles[2]={a,b};
    for (unsigned i=0;i<SAMPLE_COUNT;i++) {
        if (escaped(api)) return MINI_ERR_NOT_READY;
        uint64_t start=api->time_location->monotonic_us();
        for (unsigned j=0;j<2;j++) {
            mini_adc_sample_t x={.struct_size=sizeof(x)};
            mini_result_t r=api->adc->read(handles[j],&x);
            if (r!=MINI_OK) return r;
            if (x.raw>4095u || x.millivolts_valid>1u) return strict ? MINI_ERR_INVALID : MINI_ERR_IO;
            if (strict && (x.raw==4095u || (duty>=DEFAULT_LIMIT && x.raw==0u) ||
                           !x.millivolts_valid || x.millivolts>UINT32_MAX-m->mv[j]))
                return MINI_ERR_INVALID;
            m->raw[j]+=x.raw;
            if (!x.millivolts_valid || x.millivolts>UINT32_MAX-m->mv[j]) m->valid[j]=0;
            else m->mv[j]+=x.millivolts;
        }
        if (i+1u<SAMPLE_COUNT) while(api->time_location->monotonic_us()-start<137u) { }
    }
    for (unsigned j=0;j<2;j++) if (!m->valid[j]) m->mv[j]=0;
    return MINI_OK;
}
/* Check and report each field independently; never dereference an optional tail
 * until the containing structure says the field exists. */
static int has_services(const mini_api_t *a)
{
    if (!a) return 0;
    int ok=1;
#define CHECK(label, expr) do { int pass=(expr) ? 1 : 0; diagnostic(a,label,pass); if (!pass) ok=0; } while (0)
#define FIELD_OK(ptr, type, field) ((ptr) && (ptr)->struct_size>=FIELD_END(type,field))
    diagnostic(a,"API version actual",(int32_t)a->api_version);
    diagnostic(a,"API version required",(int32_t)MINISHELL_API_VERSION);
    diagnostic(a,"API size actual",(int32_t)a->struct_size);
    diagnostic(a,"API size required",(int32_t)FIELD_END(mini_api_t,adc));
    CHECK("API version valid",a->api_version==MINISHELL_API_VERSION);
    CHECK("API size valid",a->struct_size>=FIELD_END(mini_api_t,adc));
    const mini_serial_api_t *serial=FIELD_OK(a,mini_api_t,serial) ? a->serial : NULL;
    const mini_pwm_api_t *pwm=FIELD_OK(a,mini_api_t,pwm) ? a->pwm : NULL;
    const mini_adc_api_t *adc=FIELD_OK(a,mini_api_t,adc) ? a->adc : NULL;
    const mini_time_location_api_t *time=FIELD_OK(a,mini_api_t,time_location) ? a->time_location : NULL;
    CHECK("Serial present",serial);
    CHECK("PWM present",pwm);
    CHECK("ADC present",adc);
    CHECK("Time present",time);
#define REPORT_SIZE(label, ptr, type, last) do {     diagnostic(a,label " size actual",(ptr) ? (int32_t)(ptr)->struct_size : -1);     diagnostic(a,label " size required",(int32_t)FIELD_END(type,last));     CHECK(label " size valid", FIELD_OK(ptr,type,last)); } while (0)
    REPORT_SIZE("Serial",serial,mini_serial_api_t,close);
    REPORT_SIZE("PWM",pwm,mini_pwm_api_t,close);
    REPORT_SIZE("ADC",adc,mini_adc_api_t,close);
    REPORT_SIZE("Time",time,mini_time_location_api_t,sleep_ms);
    uint64_t serial_caps=FIELD_OK(serial,mini_serial_api_t,capabilities) ? serial->capabilities : 0u;
    uint64_t pwm_caps=FIELD_OK(pwm,mini_pwm_api_t,capabilities) ? pwm->capabilities : 0u;
    uint64_t adc_caps=FIELD_OK(adc,mini_adc_api_t,capabilities) ? adc->capabilities : 0u;
    uint64_t time_caps=FIELD_OK(time,mini_time_location_api_t,capabilities) ? time->capabilities : 0u;
#define REPORT_CAPS(label, caps, required) do {     diagnostic_hex32(a,label " caps low",(uint32_t)(caps));     diagnostic_hex32(a,label " caps high",(uint32_t)((caps)>>32));     diagnostic_hex32(a,label " caps required low",(uint32_t)(required));     diagnostic_hex32(a,label " caps required high",(uint32_t)((required)>>32)); } while (0)
    REPORT_CAPS("Serial",serial_caps,MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE);
    REPORT_CAPS("PWM",pwm_caps,MINI_PWM_CAP_OUTPUT);
    REPORT_CAPS("ADC",adc_caps,MINI_ADC_CAP_READ);
    REPORT_CAPS("Time",time_caps,0ull);
    CHECK("Serial caps valid",(serial_caps&(MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE))==(MINI_SERIAL_CAP_READ|MINI_SERIAL_CAP_WRITE));
    CHECK("PWM caps valid",(pwm_caps&MINI_PWM_CAP_OUTPUT)!=0);
    CHECK("ADC caps valid",(adc_caps&MINI_ADC_CAP_READ)!=0);
#define CALLBACK(label,ptr,type,field) CHECK(label " " #field,FIELD_OK(ptr,type,field) && (ptr)->field!=NULL)
    CALLBACK("Serial",serial,mini_serial_api_t,open);
    CALLBACK("Serial",serial,mini_serial_api_t,read);
    CALLBACK("Serial",serial,mini_serial_api_t,write);
    CALLBACK("Serial",serial,mini_serial_api_t,close);
    CALLBACK("PWM",pwm,mini_pwm_api_t,open);
    CALLBACK("PWM",pwm,mini_pwm_api_t,set_duty);
    CALLBACK("PWM",pwm,mini_pwm_api_t,close);
    CALLBACK("ADC",adc,mini_adc_api_t,open);
    CALLBACK("ADC",adc,mini_adc_api_t,read);
    CALLBACK("ADC",adc,mini_adc_api_t,close);
    CALLBACK("Time",time,mini_time_location_api_t,monotonic_us);
    CALLBACK("Time",time,mini_time_location_api_t,sleep_ms);
#undef CALLBACK
#undef REPORT_CAPS
#undef REPORT_SIZE
#undef FIELD_OK
#undef CHECK
    return ok;
}

typedef struct {
    mini_digital_io_t vee, vbias;
    uint32_t mode, vee_level;
} bias_t;

static int gpio_ok(const mini_api_t *api, const char *stage, mini_result_t r)
{
    if (r==MINI_OK) return 1;
    diagnostic(api,stage,r);
    return 0;
}

static int select_bias(const mini_api_t *api, bias_t *b, uint32_t mode)
{
    if (api->struct_size<FIELD_END(mini_api_t,digital_io)) return 0;
    const mini_digital_io_api_t *io=api->digital_io;
    if (!b->vee) {
        if (!io || io->struct_size<FIELD_END(mini_digital_io_api_t,close) ||
            !(io->capabilities & MINI_DIGITAL_IO_CAP_OUTPUT) ||
            !io->open || !io->write || !io->close)
            return gpio_ok(api,"Digital I/O unavailable",MINI_ERR_UNSUPPORTED);
        mini_digital_io_config_t cfg={sizeof(cfg),15,MINI_DIGITAL_IO_MODE_OUTPUT,0};
        mini_digital_io_t line=MINI_DIGITAL_IO_INVALID;
        if (!gpio_ok(api,"open G15",io->open(&cfg,&line))) return 0;
        b->vee=line;
        cfg.line_id=13;
        if (!gpio_ok(api,"open G13",io->open(&cfg,&line))) return 0;
        b->vbias=line;
    }
    /* Track VEE separately so a failed final write can unwind the new rail. */
    if (!gpio_ok(api,"deassert G13",io->write(b->vbias,b->vee_level))) return 0;
    uint32_t vee=mode==BIAS_P;
    if (vee!=b->vee_level) {
        if (!gpio_ok(api,"write G15",io->write(b->vee,vee))) return 0;
        b->vee_level=vee;
    }
    if (!gpio_ok(api,"write G13",io->write(b->vbias,mode==BIAS_N))) return 0;
    b->mode=mode;
    return 1;
}

static int bias_off(const mini_api_t *api, bias_t *b)
{
    if (!b->vee) return 1;
    const mini_digital_io_api_t *io=api->digital_io;
    int ok=1;
    if (b->vbias)
        ok &= gpio_ok(api,"deassert G13",io->write(b->vbias,b->vee_level));
    if (gpio_ok(api,"zero G15",io->write(b->vee,0))) b->vee_level=0;
    else ok=0;
    if (b->vbias)
        ok &= gpio_ok(api,"zero G13",io->write(b->vbias,0));
    if (ok) b->mode=BIAS_OFF;
    return ok;
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv; const mini_api_t *api=mini_api_get();
    int available=has_services(api);
    diagnostic(api,"required API availability",available);
    if (api) {
        diagnostic(api,"API Serial present",api->struct_size>=FIELD_END(mini_api_t,serial) && api->serial!=NULL);
        diagnostic(api,"API PWM present",api->struct_size>=FIELD_END(mini_api_t,pwm) && api->pwm!=NULL);
        diagnostic(api,"API ADC present",api->struct_size>=FIELD_END(mini_api_t,adc) && api->adc!=NULL);
        diagnostic(api,"API Time present",api->struct_size>=FIELD_END(mini_api_t,time_location) && api->time_location!=NULL);
    }
    if (!available) { diagnostic(api,"exit: required API unavailable",2); return 2; }
    bias_t bias={0}; int pending_quit=0;
    mini_serial_t serial=MINI_SERIAL_INVALID; mini_pwm_t pwm=MINI_PWM_INVALID;
    mini_adc_t adc6=MINI_ADC_INVALID, adc5=MINI_ADC_INVALID; int result=0;
    uint32_t actual=0, duty=0; const char *failure=NULL; uint32_t failure_id=0;
    mini_pwm_config_t pc={sizeof(pc),4,10000,12};
    mini_adc_config_t ac={sizeof(ac),6};
    const char *reason="normal"; mini_result_t stage=api->serial->open("usb:jtag",&serial);
    diagnostic(api,"USB Serial open",stage);
    if (stage!=MINI_OK) { diagnostic(api,"exit: USB Serial open failed",3); return 3; }
    stage=api->pwm->open(&pc,&pwm,&actual); diagnostic(api,"PWM open",stage);
    if (stage!=MINI_OK) { reason="PWM open"; goto setup_failure; }
    stage=api->pwm->set_duty(pwm,0); diagnostic(api,"PWM initial zero",stage);
    if (stage!=MINI_OK) { reason="PWM initial zero"; goto setup_failure; }
    stage=api->adc->open(&ac,&adc6); diagnostic(api,"ADC6 open",stage);
    if (stage!=MINI_OK) { reason="ADC6 open"; goto setup_failure; }
    ac.line_id=5; stage=api->adc->open(&ac,&adc5); diagnostic(api,"ADC5 open",stage);
    if (stage!=MINI_OK) { reason="ADC5 open"; goto setup_failure; }
    diagnostic(api,"READY; awaiting HELLO (60 seconds), duty",0);
    {
        char input[LINE_CAP]; uint32_t len=0; int cr_seen=0, discard=0, hello=0, extended=0, readback=0; uint64_t last=api->time_location->monotonic_us();
        for (;;) {
            if (escaped(api)) { reason="local Esc"; result=4; break; }
            if (api->time_location->monotonic_us()-last >= (hello ? IDLE_US : INITIAL_US)) {
                reason=hello ? "idle timeout" : "initial HELLO timeout";
                diagnostic(api,reason,MINI_ERR_TIMEOUT); result=4; break;
            }
            char ch=0; uint32_t n=0; mini_result_t r=api->serial->read(serial,&ch,1,&n,25);
            if (r==MINI_ERR_TIMEOUT) continue;
            if (r!=MINI_OK || n!=1) {
                diagnostic(api,"serial read failure",r); diagnostic(api,"serial read count",(int32_t)n);
                reason="serial read failure"; result=4; break;
            }
            /* A completed shell command can leave additional bytes in the shared
             * RX stream. Discard complete invalid lines until HELLO, without
             * moving the initial deadline or allowing any PWM command. */
            if (!hello && api->time_location->monotonic_us()-last>=INITIAL_US) {
                reason="initial HELLO timeout"; diagnostic(api,reason,MINI_ERR_TIMEOUT); result=4; break;
            }
            if (discard) {
                if (ch=='\n') { discard=0; len=0; cr_seen=0; }
                continue;
            }
            if (ch=='\r') {
                if (cr_seen) {
                    if (!hello) { discard=1; continue; }
                    input[len]=0; failure_id=parse_command(input).id; failure="line"; reason="invalid input line"; result=4; break;
                }
                cr_seen=1; continue;
            }
            if (cr_seen && ch!='\n') {
                if (!hello) { discard=1; continue; }
                input[len]=0; failure_id=parse_command(input).id; failure="line"; reason="invalid input line"; result=4; break;
            }
            cr_seen=0;
            if (ch!='\n') {
                if (len+1u>=sizeof(input) || (unsigned char)ch<32u || (unsigned char)ch>126u) {
                    if (!hello) { discard=1; continue; }
                    input[len]=0; command_t partial=parse_command(input);
                    failure_id=partial.id; failure="line"; reason="invalid input line"; result=4; break;
                }
                input[len++]=ch; continue;
            }
            input[len]=0; len=0; command_t c=parse_command(input);
            if (!hello && c.kind!=CMD_HELLO) continue;
            line_t out=reply(c.id,"OK ");
            if (c.kind==CMD_BAD) { failure_id=c.id; failure="command"; reason="invalid command"; result=4; break; }
            int shutdown_failed=0, terminal_read=0;
            if (c.kind==CMD_HELLO) { num(&out,1); hello=1; readback=0; }
            else if ((c.kind==CMD_BIAS && (duty || extended)) ||
                     (c.kind==CMD_EXTEND && bias.mode!=BIAS_OFF) ||
                     (c.kind==CMD_SET && bias.mode==BIAS_P && c.code)) {
                failure_id=c.id; failure="state"; reason="invalid bias state"; result=4; break;
            } else if (c.kind==CMD_BIAS) {
                if (!select_bias(api,&bias,c.code)) {
                    failure_id=c.id; failure="bias"; reason="BIAS failed"; result=4; break;
                }
                num(&out,bias.mode);
            } else if (c.kind==CMD_EXTEND) { extended=1; readback=0; num(&out,EXTENDED_LIMIT); }
            else if (c.kind==CMD_SET) {
                if (c.code>(extended ? EXTENDED_LIMIT : DEFAULT_LIMIT)) {
                    failure_id=c.id; failure="limit"; reason="duty limit"; result=4; break;
                }
                if (extended && (c.code>DEFAULT_LIMIT || duty>DEFAULT_LIMIT)) {
                    if (c.code<=duty || c.code-duty>EXTENDED_STEP) {
                        failure_id=c.id; failure="step"; reason="invalid extended step"; result=4; break;
                    }
                    if (!readback) { failure_id=c.id; failure="readback"; reason="readback required"; result=4; break; }
                }
                readback=0;
                if (api->pwm->set_duty(pwm,c.code)!=MINI_OK || wait_settle(api)!=MINI_OK) {
                    failure_id=c.id; failure="set"; reason="SET failed or aborted"; result=4; break;
                }
                duty=c.code; num(&out,duty);
            } else if (c.kind==CMD_READ) {
                measurements_t m; mini_result_t measured=measure(api,adc6,adc5,extended,duty,&m);
                if (measured!=MINI_OK) {
                    failure_id=c.id; failure=(extended && measured==MINI_ERR_INVALID) ? "adc_invalid" : "read";
                    reason="ADC read failed or invalid"; result=4; break;
                }
                uint32_t sampled_duty=duty;
                int reached=extended && (duty==EXTENDED_LIMIT ||
                    m.mv[0]>=VOLTAGE_LIMIT_SUM || m.mv[1]>=VOLTAGE_LIMIT_SUM ||
                    (m.mv[0]>=m.mv[1] && m.mv[0]-m.mv[1]>=DIFFERENTIAL_LIMIT_SUM));
                if (reached) {
                    stage=api->pwm->set_duty(pwm,0);
                    shutdown_failed=stage!=MINI_OK;
                    if (shutdown_failed) {
                        diagnostic(api,"terminal PWM zero",stage);
                        stage=api->pwm->close(pwm); diagnostic(api,"terminal PWM close",stage);
                        pwm=MINI_PWM_INVALID;
                    } else duty=0;
                    terminal_read=1; readback=0;
                } else if (extended) readback=1;
                out=reply(c.id,"DATA "); num(&out,sampled_duty);
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.raw[j]); }
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.mv[j]); }
                for (unsigned j=0;j<2;j++) { word(&out," "); num(&out,m.valid[j]); }
            } else {
                if (c.kind==CMD_QUIT && bias.vee) {
                    pending_quit=1; failure_id=c.id; reason="QUIT"; break;
                }
                stage=api->pwm->set_duty(pwm,0);
                int off=bias_off(api,&bias);
                if (stage!=MINI_OK || !off) {
                    failure_id=c.id; failure="stop"; reason="STOP failed"; result=4; break;
                }
                duty=0; readback=0; num(&out,0);
            }
            if (send_line(api,serial,&out)!=MINI_OK) {
                if (shutdown_failed) { failure_id=c.id; failure="shutdown"; reason="terminal shutdown failed"; result=5; }
                else { reason="serial write failure"; result=4; }
                break;
            }
            if (shutdown_failed) { failure_id=c.id; failure="shutdown"; reason="terminal shutdown failed"; result=5; break; }
            if (terminal_read) {
                line_t limit=reply(c.id,"ERR limit");
                if (send_line(api,serial,&limit)!=MINI_OK) { reason="serial write failure"; result=4; break; }
                reason="terminal limit"; break;
            }
            if (c.kind==CMD_QUIT) { reason="QUIT"; break; }
            last=api->time_location->monotonic_us();
        }
    }
    goto cleanup;
setup_failure:
    failure="setup"; result=3;
cleanup:
    if (!bias_off(api,&bias)) result=5;
    if (pwm) {
        stage=api->pwm->set_duty(pwm,0); diagnostic(api,"cleanup PWM zero",stage);
        if(stage!=MINI_OK) {
            result=5; stage=api->pwm->close(pwm); diagnostic(api,"cleanup PWM",stage);
            pwm=MINI_PWM_INVALID;
        }
    }
    if (bias.vbias && !gpio_ok(api,"close G13",api->digital_io->close(bias.vbias))) result=5;
    if (bias.vee && !gpio_ok(api,"close G15",api->digital_io->close(bias.vee))) result=5;
    if (pending_quit) {
        line_t out=reply(failure_id,result ? "ERR stop" : "OK 0");
        if (send_line(api,serial,&out)!=MINI_OK && !result) { reason="serial write failure"; result=4; }
    }
    if (failure) { line_t err=reply(failure_id,"ERR "); word(&err,failure); (void)send_line(api,serial,&err); }
    if (adc5) { stage=api->adc->close(adc5); diagnostic(api,"cleanup ADC5",stage); if(stage!=MINI_OK) result=5; }
    if (adc6) { stage=api->adc->close(adc6); diagnostic(api,"cleanup ADC6",stage); if(stage!=MINI_OK) result=5; }
    if (pwm) { stage=api->pwm->close(pwm); diagnostic(api,"cleanup PWM",stage); if(stage!=MINI_OK) result=5; }
    stage=api->serial->close(serial); diagnostic(api,"cleanup USB Serial",stage); if(stage!=MINI_OK) result=5;
    diagnostic(api,reason,result);
    diagnostic(api,"exit result",result);
    return result;
}
