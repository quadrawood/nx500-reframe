/* SPDX-License-Identifier: AGPL-3.0-only */
#pragma once
/* Four rotated luma taps and one chroma pair per network pixel. No image-sized
 * scratch space. Return the detected box in template reference coordinates. */
struct roll_axis { int x[3], y[3]; };

static inline struct roll_axis roll_axis_at(int i,int size,int start,int length,
                                            int extent,int ax,int ay)
{
    struct roll_axis a;
    for (int k=0;k<3;++k) {
        int u=start+(4*i+1+k)*length/(4*size);
        int z=2*u+1-extent;
        a.x[k]=ax*z;
        a.y[k]=ay*z;
    }
    return a;
}

static inline int roll_sample(int u,int v)
{
    int x=eye_limit(u>>15,0,AF_WIDTH-1);
    int y=eye_limit(v>>15,0,AF_HEIGHT-1);
    return y*AF_WIDTH+x;
}

API unsigned portrait_search_roll(struct portrait_search *work,const uint8_t *frame,
                                  const struct portrait_roll *r,
                                  struct portrait_box faces[FACE_LIMIT],enum portrait_turn turn)
{
    const struct portrait_view v=r->view;
    if (v.width<=0 || v.height<=0 || v.left<0 || v.top<0 ||
        v.left>AF_WIDTH-v.width || v.top>AF_HEIGHT-v.height ||
        (unsigned)turn>portrait_ccw) return 0;
    bool side=turn==portrait_cw || turn==portrait_ccw;
    bool reverse_x=turn==portrait_cw || turn==portrait_inverted;
    bool reverse_y=turn==portrait_ccw || turn==portrait_inverted;
    struct roll_axis columns[SEARCH_W];
    for (int x=0;x<SEARCH_W;++x) {
        int i=reverse_x?SEARCH_W-1-x:x;
        columns[x]=side?roll_axis_at(i,SEARCH_W,v.top,v.height,AF_HEIGHT,r->s,r->c)
                       :roll_axis_at(i,SEARCH_W,v.left,v.width,AF_WIDTH,r->c,-r->s);
    }
    int8_t *dst=work->input;
    for (int y=0;y<SEARCH_H;++y) {
        int j=reverse_y?SEARCH_H-1-y:y;
        struct roll_axis row=side?roll_axis_at(j,SEARCH_H,v.left,v.width,AF_WIDTH,r->c,-r->s)
                                 :roll_axis_at(j,SEARCH_H,v.top,v.height,AF_HEIGHT,r->s,r->c);
        for (int k=0;k<3;++k) {
            row.x[k]+=(AF_WIDTH+2*r->dx)*16384;
            row.y[k]+=(AF_HEIGHT+2*r->dy)*16384;
        }
        for (int x=0;x<SEARCH_W;++x,dst+=3) {
            const struct roll_axis *col=columns+x;
            int total=0;
            for (int a=0;a<=2;a+=2)
                for (int b=0;b<=2;b+=2)
                    total+=frame[roll_sample(col->x[a]+row.x[b],col->y[a]+row.y[b])];
            int u=eye_limit((col->x[1]+row.x[1])>>15,0,AF_WIDTH-1);
            int z=eye_limit((col->y[1]+row.y[1])>>15,0,AF_HEIGHT-1);
            write_pixel(dst,(total+2)>>2,frame+(AF_HEIGHT+z/2)*AF_WIDTH+(u&~1));
        }
    }
    const int8_t *maps[12];
    search_forward(work->input,work->arena,maps);
    return decode_view(work,maps,&v,PORTRAIT_SCORE_LIMIT,faces,NULL,turn,true);
}
