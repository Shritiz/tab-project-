// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../protection.h"
int main(void)
{
    unsigned int a = ts_probe_alerts(1,0,15,3);
    assert(a == 0x5c);
    assert(!strcmp(ts_screen(TS_W_JEITA_MISMATCH,a),"review_required"));
    printf("Tablet replay: 0x%02x review_required\n",a);
    assert(ts_probe_alerts(0,0,0,0)==1);
    assert(ts_probe_alerts(1,-1,15,2)==2);
    assert(ts_probe_alerts(1,66,-1,2)==2);
    assert(ts_probe_alerts(1,66,128,-1)==32);
    assert(ts_probe_alerts(1,66,128,2)==0);
    assert(!strcmp(ts_screen(0,0),"hardware_unverified"));
    assert(!strcmp(ts_screen(0,2),"incomplete"));
    assert(!strcmp(ts_screen(TS_F_STALE,1),"shadow_inhibit"));
    for (int c=0;c<256;c++) for (int t=0;t<256;t++) {
        a=ts_probe_alerts(1,c,t,2);
        assert((a==0)==((c&66)==66 && t>=128));
    }
    puts("Protection decoder tests passed");
}
