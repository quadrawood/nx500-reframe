/* SPDX-License-Identifier: AGPL-3.0-only */
#pragma once

/* Keep the last detector-confirmed templates immutable. All angles are
 * relative to that observation, in image degrees, positive CCW. */
static int roll_sin(int degrees)
{
    static const int16_t quarter[91]={
        0,286,572,857,1143,1428,1713,1997,2280,2563,2845,3126,3406,
        3686,3964,4240,4516,4790,5063,5334,5604,5872,6138,6402,6664,6924,
        7182,7438,7692,7943,8192,8438,8682,8923,9162,9397,9630,9860,10087,
        10311,10531,10749,10963,11174,11381,11585,11786,11982,12176,12365,12551,12733,
        12911,13085,13255,13421,13583,13741,13894,14044,14189,14330,14466,14598,14726,
        14849,14968,15082,15191,15296,15396,15491,15582,15668,15749,15826,15897,15964,
        16026,16083,16135,16182,16225,16262,16294,16322,16344,16362,16374,16382,16384,
    };
    if (degrees<0) degrees+=360;
    if (degrees>=360) degrees-=360;
    int a=degrees>=180 ? degrees-180 : degrees;
    int v=quarter[a>90?180-a:a];
    return degrees>=180 ? -v : v;
}

static struct portrait_roll roll_transform(int angle, int x, int y)
{
    const int c=roll_sin(angle+90),s=roll_sin(angle);
    return (struct portrait_roll){face_filter.confirmed_view,c,s,x,y};
}

/* Sample in pixel-center coordinates. Keep accumulation in signed 32 bits.
 * The Q10 squared normalized correlation uses 64-bit products after scaling. */
static int roll_quality(const struct pattern *p, const uint8_t *frame,
                        const struct portrait_roll *m)
{
    if (p->energy<T_N*T_N*12) return 0;
    int total=0, ss=0, dot=0;
    for (int j=0;j<TY;++j) {
        int ry=2*(p->y+p->ys[j])+1-FRAME_HEIGHT;
        int bx=m->s*ry+((FRAME_WIDTH+2*m->dx)*16384);
        int by=m->c*ry+((FRAME_HEIGHT+2*m->dy)*16384);
        for (int i=0;i<TX;++i) {
            int rx=2*(p->x+p->xs[i])+1-FRAME_WIDTH;
            int u=(bx+m->c*rx)>>15, v=(by-m->s*rx)>>15;
            if ((unsigned)u>=FRAME_WIDTH || (unsigned)v>=FRAME_HEIGHT) return 0;
            int z=frame[v*FRAME_WIDTH+u];
            total+=z;
            ss+=z*z;
            dot+=p->pixels[j*TX+i]*z;
        }
    }
    int energy=T_N*ss-total*total, cov=T_N*dot-total*p->sum;
    if (energy<T_N*T_N*8 || cov<=0) return 0;
    uint64_t a=(unsigned)cov>>5;
    return (int)((a*a*1024)/((uint64_t)(energy>>5)*(p->energy>>5)));
}

static bool follow_roll(const uint8_t *frame, const struct face_template *e,
                        struct native_box *result)
{
    const bool live=face_filter.roll.active;
    const struct native_box b=e->box;
    if (b.width<32 || b.height<32) return false;
    const int last=live?face_filter.roll.angle:0;
    const int velocity=live?face_filter.roll.velocity:0;
    int x=live?face_filter.roll.x:e->dx, y=live?face_filter.roll.y:e->dy;
    int best=0, angle=last;
    /* Test constant angular velocity, stopping, and the immediate neighborhood.
     * A full bounded sweep is reserved for the start or a poor prediction. */
    const int guesses[]={last+velocity,last,last+velocity-2,last+velocity+2};
    if (live) {
        for (unsigned i=0;i<4 && best<940;++i) {
            const struct portrait_roll m=roll_transform(guesses[i],x,y);
            int q=roll_quality(&e->appearance,frame,&m);
            if (q>best) { best=q; angle=guesses[i]; }
        }
    }
    if (best<740) {
        for (int d=-18;d<=18;d+=2) {
            if (!live && !d) continue;
            struct portrait_roll m=roll_transform(last+d,x,y);
            int q=roll_quality(&e->appearance,frame,&m);
            if (q>best) { best=q; angle=last+d; }
        }
    }
    /* A few pixels of apparent displacement can be due to the first degrees
     * of rotation. Test the original optical center before accepting drift. */
    if (!live && (x || y) && best<930) {
        for (int d=-18;d<=18;d+=2) {
            if (!d) continue;
            struct portrait_roll m=roll_transform(d,0,0);
            int q=roll_quality(&e->appearance,frame,&m);
            if (q>best) { best=q; angle=d; x=0; y=0; }
        }
    }
    if (best<940) {
        const int around=angle;
        for (int d=-1;d<=1;d+=2) {
            struct portrait_roll m=roll_transform(around+d,x,y);
            int q=roll_quality(&e->appearance,frame,&m);
            if (q>best) { best=q; angle=around+d; }
        }
    }
    if (live && best<875 && best>300) {
        int x0=x,y0=y;
        for (int j=-1;j<=1;++j)
            for (int i=-1;i<=1;++i) {
                struct portrait_roll trial=roll_transform(angle,x0+i,y0+j);
                int q=roll_quality(&e->appearance,frame,&trial);
                if (q>best+14) { best=q; x=x0+i; y=y0+j; }
            }
    }
    /* An off-axis target can translate during the roll. On an ambiguous
     * match only, search a bounded set of small angle/translation pairs.
     * Use both templates for selection. Do not relax the acceptance gate. */
    struct portrait_roll trial=roll_transform(angle,x,y);
    int detail=best>=710 ? roll_quality(&e->detail,frame,&trial) : 0;
    if ((best<710 || detail<670) && best>350 && (live || abs(angle)>=2)) {
        int score=0;
        const int ax=x,ay=y,center=angle;
        const int deltas[]={0,-2,2,-4,4};
        for (unsigned k=0;k<5 && score<1780;++k) {
            const int a=center+deltas[k];
            if (!live && abs(a)<2) continue;
            const int co=roll_sin(a+90),si=roll_sin(a);
            const int rx=2*b.x+b.width-FRAME_WIDTH,ry=2*b.y+b.height-FRAME_HEIGHT;
            const int offset_x=(((trial.c-co)*rx+(trial.s-si)*ry+16384)>>15);
            const int offset_y=(((trial.c-co)*ry-(trial.s-si)*rx+16384)>>15);
            for (int j=-1;j<=1;++j)
                for (int i=-1;i<=1;++i) {
                    struct portrait_roll alt=roll_transform(a,ax+offset_x+i,ay+offset_y+j);
                    int shape=roll_quality(&e->appearance,frame,&alt);
                    if (shape<710) continue;
                    int inner=roll_quality(&e->detail,frame,&alt);
                    if (inner>=670 && shape+inner>score) {
                        x=alt.dx; y=alt.dy; best=shape; angle=a;
                        detail=inner; score=shape+inner;
                    }
                }
        }
    }
    if ((!live && abs(angle)<2) || best<710 || detail<670) return false;
    int rate=eye_limit(angle-last,-18,18);
    if (angle>180) angle-=360;
    if (angle<=-180) angle+=360;
    const struct portrait_roll m=roll_transform(angle,x,y);
    int rx=2*b.x+b.width-FRAME_WIDTH,ry=2*b.y+b.height-FRAME_HEIGHT;
    int cx=((rx*m.c+ry*m.s+16384)>>15)+FRAME_WIDTH/2+x;
    int cy=((ry*m.c-rx*m.s+16384)>>15)+FRAME_HEIGHT/2+y;
    /* Use a partial expansion to keep AF near the face at oblique angles. */
    int cross=abs(roll_sin(angle*2));
    int w=(abs(m.c)*b.width+abs(m.s)*b.height+8192)>>14;
    int h=(abs(m.s)*b.width+abs(m.c)*b.height+8192)>>14;
    w-=w*cross>>17;
    h-=h*cross>>17;
    struct native_box next={cx-w/2,cy-h/2,w,h};
    if (!eye_box_in_frame(as_eye_box(next),FRAME_WIDTH,FRAME_HEIGHT)) return false;
    face_filter.roll.angle=angle;
    face_filter.roll.velocity=rate;
    face_filter.roll.x=x;
    face_filter.roll.y=y;
    face_filter.roll.active=true;
    *result=next;
    return true;
}

/* Verify in reference coordinates. A match renews the deadline, while a
 * carried box alone never extends the original 600 ms verification limit. */
static void verify_roll(const uint8_t *frame,uint64_t now,struct native_box current)
{
    const int angle=face_filter.roll.angle;
    struct portrait_roll m=roll_transform(angle,face_filter.roll.x,face_filter.roll.y);
    struct portrait_box observed[FACE_CAPACITY];
    struct eye_box anchor=as_eye_box(face_filter.entries[0].box),matched;
    uint64_t start=sample_clock(CLOCK_MONOTONIC);
    start_search(3,m.view,face_filter.turn,false);
    unsigned n=portrait_search_roll(model,frame,&m,observed,face_filter.turn);
    stop_search(n,observed);
    store_boxes(observed,n);
    scope.fresh=matching_face(&anchor,50,&matched,false);
    uint64_t end=sample_clock(CLOCK_MONOTONIC);
    const uint64_t cost=end>=now?end-now:0;
    const unsigned us=end>=start && start?(unsigned)((end-start)/1000):0;
    portrait_face_trace[TRACE_SEARCHES]++;
    portrait_face_trace[TRACE_LAST_US]=us;
    if (us>portrait_face_trace[TRACE_MAX_US]) portrait_face_trace[TRACE_MAX_US]=us;
    portrait_face_trace[TRACE_SMALL_SEARCHES]+=m.view.width*m.view.height<=192*128;
    face_filter.last_search_end=end;
    face_filter.last_search_cost=cost;
    face_filter.next_search=now+SEARCH_LOCKED_NS+(cost<120000000?cost:120000000);
    if (!scope.fresh) return;
    face_filter.verified_at=now;
    face_filter.retry_confirmed=false;
    /* Return to ordinary tracking only after a verified pause near a quadrant. */
    int steps=(angle+(angle>=0?45:-45))/90;
    if (abs(angle-90*steps)<=2 && !face_filter.roll.velocity) {
        enum portrait_turn turn=(enum portrait_turn)((face_filter.turn+steps+4)&3);
        int vx=m.view.left*2+m.view.width-FRAME_WIDTH;
        int vy=m.view.top*2+m.view.height-FRAME_HEIGHT;
        int w=(steps%2)?m.view.height:m.view.width;
        int h=(steps%2)?m.view.width:m.view.height;
        /* Preserve the verified scale if the rotated ROI extends beyond the
         * sensor. The roll sampler already handles edges by replication. */
        if (w>FRAME_WIDTH || h>FRAME_HEIGHT) return;
        scope.boxes[0]=current;
        scope.box_count=1;
        remember_faces(frame,now,turn);
        int left=((vx*m.c+vy*m.s+16384)>>15)+(FRAME_WIDTH-w)/2+m.dx;
        int top=((vy*m.c-vx*m.s+16384)>>15)+(FRAME_HEIGHT-h)/2+m.dy;
        face_filter.confirmed_view=(struct portrait_view){
            eye_limit(left,0,FRAME_WIDTH-w),eye_limit(top,0,FRAME_HEIGHT-h),w,h};
        face_filter.roll.settled=true;
        portrait_face_trace[TRACE_TURN]=turn;
    }
}
