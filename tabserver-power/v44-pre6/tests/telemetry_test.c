#include <assert.h>
#include <string.h>
#include "../monitor.h"
#include "../telemetry.h"
int main(void) {
    struct ts_input empty={0}, a={.usb_ok=1,.battery_ok=1,.start_online=1,.end_online=1,
        .uv=4391000,.ua=1000400,.battery_uw=2354000}, b;
    a.usb_uw=ts_power(a.uv,a.ua);
    ts_review(&a,&empty);
    assert(a.residual==2038756 && !strcmp(ts_quality(&a,1),"valid"));
    assert(!strcmp(ts_quality(&a,0),"stale"));
    b=a; b.usb_uw=ts_power(5244000,800);
    ts_review(&b,&a);
    assert(b.transition && b.mismatch && !strcmp(ts_quality(&b,1),"inconsistent"));
    b=a; b.duration=251; ts_review(&b,&a);
    assert(!b.valid && b.gaps==1);
    b=a; b.usb_ok=0; ts_review(&b,&a);
    assert(!strcmp(ts_quality(&b,1),"unavailable"));
    b=a; b.settled=950000; ts_review(&b,&a);
    assert(!strcmp(ts_quality(&b,1),"transient"));
    b=a; b.start_online=b.end_online=0; b.usb_uw=0;
    b.battery_uw=ts_power(4000000,-500000); ts_review(&b,&a);
    assert(b.disconnects==1 && b.residual==2000000);
    assert(ts_limit(20)==1000000 && ts_limit(61)==-1);
    assert(ts_cfg_bit(64,6)==1 && ts_cfg_bit(64,0)==0 && ts_cfg_bit(65,0)==1);
    return 0;
}
