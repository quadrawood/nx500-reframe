/* The consumer publishes the confirmed switch state to both menu surfaces.
 * The backend returns success only after both complete tables are available. */
#include "lut_switch.h"

typedef uint32_t word;
static const char title[]="画面向导 LUT 覆盖";
static const char off[]="关闭";
static const char on[]="开启";

__attribute__((visibility("default"))) int nx500_lut_switch_init(struct lut_switch *menu,int (*backend)(int))
{
    if (!backend) return 0;
    menu->options[0][0]=(struct row){(word)off,0,lut_key,0,0,{0}};
    menu->options[0][1]=(struct row){(word)on,0,lut_key,1,0,{0}};
    /* The OEM getter returns zero for this new domain. Zero marks the active option. */
    menu->options[1][0]=(struct row){(word)off,0,lut_key,1,0,{0}};
    menu->options[1][1]=(struct row){(word)on,0,lut_key,0,0,{0}};
    menu->set=backend;
    menu->mode=0;
    menu->parent=(struct row){(word)title,0,lut_key,2,(word)menu->options[0],{0}};
    return 1;
}

__attribute__((visibility("default"))) int nx500_lut_switch_commit(struct lut_switch *menu,word visible,unsigned token)
{
    if (!menu->set || token>1 || visible!=menu->parent.children) return 0;
    if (!token) return 1;
    int previous=menu->mode;
    int next=!previous;
    if (!nx500_pw_update_display(previous) || !menu->set(next)) return 0;
    if (!nx500_pw_update_display(next)) {
        return menu->set(previous)?0:-1;
    }
    nx500_lut_switch_reflect(menu,next);
    return 1;
}

void nx500_lut_switch_reflect(struct lut_switch *menu,int mode)
{
    menu->mode=mode;
    menu->parent.children=(word)menu->options[mode];
}
