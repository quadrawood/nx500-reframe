#include <stdint.h>

#ifndef NX500_ROW_DEFINED
struct row { uint32_t title, icon, domain, count, children, extra[4]; };
#endif
struct lut_switch {
    struct row parent;
    struct row options[2][2];
    int (*set)(int);
    int mode;
};

enum { lut_key=0x9c2 };
int nx500_lut_switch_init(struct lut_switch *, int (*)(int));
int nx500_lut_switch_commit(struct lut_switch *, uint32_t, unsigned);
int nx500_pw_update_display(int);
void nx500_lut_switch_reflect(struct lut_switch *,int);
