#include "pal_channel.h"
#include "degraded/pal.h"

#include <float.h>
#include <stdio.h>

static const dg_port_spec volts={DG_VOLTS,1,DG_PAL_RATE,1,-DBL_MAX,DBL_MAX};

static dg_port stage(dg_patch *p,const char *name,dg_operator op,dg_port input) {
    dg_port node=dg_patch_add(p,name,volts,op);
    return dg_patch_connect(p,input,node,0) ? node : (dg_port){0};
}

static dg_port sum(dg_patch *p,const char *name,dg_port a,double x,dg_port b,double y) {
    dg_port out=stage(p,name,(dg_operator){.kind=DG_SUM,.gain={x,y}},a);
    return dg_patch_connect(p,b,out,1) ? out : (dg_port){0};
}

pal_channel pal_channel_compile(uint32_t seed,double echo,double noise,double channel_c,
                                double r,double rs,double c) {
    pal_channel ch={0};
    dg_patch *p=dg_patch_create();
    if (!p) return ch;
    ch.input=dg_patch_add(p,"wire",volts,(dg_operator){.kind=DG_SOURCE});
    dg_operator memory={.kind=DG_MEMORY,.delay=DG_PAL_RATE/1000000};
    dg_port reflection=stage(p,"echo",memory,ch.input);
    dg_port combined=sum(p,"reflected",ch.input,1,reflection,echo);
    dg_port random=dg_patch_add(p,"noise",volts,(dg_operator){.kind=DG_RANDOM,.noise={seed,noise}});
    ch.channel=sum(p,"channel",combined,1,random,1);
    if (channel_c>0)
        ch.channel=stage(p,"channel_rc",(dg_operator){.kind=DG_RC,.rc={100,channel_c}},ch.channel);
    ch.sync=stage(p,"sync",(dg_operator){.kind=DG_RC,.rc={r+rs,c}},ch.channel);
    ch.video=ch.channel;
    if (rs>0) {
        // Sync is the final capacitor voltage. Video uses the charge at
        // the beginning of the same interval, hence the one-tick memory.
        memory.delay=1;
        dg_port initial=stage(p,"initial",memory,ch.sync);
        ch.video=sum(p,"loaded",ch.channel,r/(r+rs),initial,rs/(r+rs));
    }
    if (ch.channel.owner && ch.video.owner && ch.sync.owner) ch.plan=dg_patch_compile(p);
    if (!ch.plan) fprintf(stderr,"PAL channel: %s\n",dg_patch_error(p));
    dg_patch_destroy(p);
    return ch;
}
