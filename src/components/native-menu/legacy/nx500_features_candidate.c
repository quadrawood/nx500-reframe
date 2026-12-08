/* NX500 1.12 feature adapters. No constructors or startup side effects. */

#define EXPORT __attribute__((visibility("default")))

struct nx500_ui_api {
    int (*get)(unsigned int key);
    void (*set)(unsigned int key, int value);
    int (*save)(unsigned int slot);
};

struct nx500_video_request {
    unsigned int width;
    unsigned int height;
    unsigned int fps;
    unsigned int target_bps;
};

#ifndef NX500_FIRMWARE_BUILD
EXPORT
#endif
int nx500_apply_no_lens(const struct nx500_ui_api *ui, int enabled)
{
    const unsigned int key = 0x9d0;
    if (!ui || !ui->get || !ui->set || !ui->save || (unsigned int)enabled > 1)
        return -1;

    int previous = ui->get(key);
    if ((unsigned int)previous > 1)
        return -1;
    if (previous == enabled)
        return 0;

    ui->set(key, enabled);
    if (ui->get(key) != enabled) {
        ui->set(key, previous);
        return -2;
    }
    if (ui->save(0) >= 0)
        return 0;
    ui->set(key, previous);
    return ui->get(key) == previous ? -3 : -4;
}

#ifndef NX500_FIRMWARE_BUILD
/* The caller supplies the stock capture command client on a worker thread.
 * The return code is the client's status; lens/shutter behavior needs hardware. */
EXPORT int nx500_apply_silent(int enabled,
                              int (*send)(int argc, const char *const *argv))
{
    if (!send || (unsigned int)enabled > 1)
        return -1;
    const char *const argv[] = {
        "cap", "capdtm", "setusr", "ADJUSTSHUTTERTYPE",
        enabled ? "0x750001" : "0x750000", 0,
    };
    return send(5, argv);
}

/* Only the new mode is handled here. Other modes stay on the stock path. */
EXPORT int nx500_get_video_request(unsigned int mode, unsigned int pal,
                                   unsigned int quality, struct nx500_video_request *request)
{
    static const unsigned int bitrates[] = {12000000, 24000000, 30000000};
    if (!request || pal > 1 || quality > 2)
        return -1;
    if (mode != 13)
        return 1;

    request->width = 2560;
    request->height = 1440;
    request->fps = pal ? 25 : 30;
    request->target_bps = bitrates[quality];
    return 0;
}
#endif
