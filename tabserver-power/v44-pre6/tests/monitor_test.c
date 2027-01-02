// SPDX-License-Identifier: GPL-2.0-only
#include <assert.h>
#include <string.h>
#include "../monitor.h"
int main(void) {
    int i;
    for(i=0;i<256;i++) {
        assert(ts_cfg_bit(i,1)==!!(i&2));
        assert(ts_cfg_bit(i,6)==!!(i&64));
        assert(ts_cfg_bit(i,7)==!!(i&128));
    }
    assert(ts_cfg_bit(-1,7)==-1);
    assert(ts_timer_minutes(-1)==-1 && ts_timer_minutes(4)==-1);
    assert(ts_timer_minutes(3)==1536 && ts_timer_minutes(2)==768);
    assert(!strcmp(ts_charge_phase(3),"full_on"));
    assert(!strcmp(ts_charge_phase(-1),"unknown"));
    assert(!strcmp(ts_flow(1,-92620),"discharging"));
    assert(!strcmp(ts_flow(0,123),"unknown"));
    assert(!strcmp(ts_flow(1,0),"zero"));
    assert(!strcmp(ts_flow(1,1),"charging"));
}
