#define _POSIX_C_SOURCE 200809L
#include <assert.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>
#include "../platform/adv/adv_usb_serial_read.h"
int main(void)
{
    int fds[2]; assert(pipe(fds)==0);
    assert(fcntl(fds[0],F_SETFL,fcntl(fds[0],F_GETFL)|O_NONBLOCK)==0);
    FILE *shared=fdopen(fds[0],"r"); assert(shared && setvbuf(shared,NULL,_IONBF,0)==0);
    uint8_t ch=0;
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_ERR_TIMEOUT);
    assert(write(fds[1],"abc",3)==3);
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_OK && ch=='a');
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_OK && ch=='b');
    assert(fgetc(shared)=='c'); /* The shell can continue on the same stream. */
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_ERR_TIMEOUT);
    assert(close(fds[1])==0);
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_ERR_IO);
    assert(close(fds[0])==0);
    assert(adv_usb_serial_read_one(shared,&ch)==MINI_ERR_IO);
    (void)fclose(shared);
    return 0;
}
