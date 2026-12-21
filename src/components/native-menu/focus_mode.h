#ifndef NX500_FOCUS_MODE_H
#define NX500_FOCUS_MODE_H

enum focus_mode {
    focus_stock = 0,
    focus_yunet_left_eye = 1, /* Migrate the previous generic eye preference. */
    focus_yunet_face = 2,
    focus_yunet_bird = 3,
    focus_bird_head = 4,
    focus_animal = 5,
    focus_animal_head = 6,
    focus_yunet_right_eye = 7,
    focus_mode_count = 8
};

static inline int focus_is_eye(int mode)
{
    return mode == focus_yunet_left_eye || mode == focus_yunet_right_eye;
}

static inline int focus_is_wildlife(int mode)
{
    return mode >= focus_yunet_bird && mode <= focus_animal_head;
}

static inline int focus_is_animal(int mode)
{
    return mode == focus_animal || mode == focus_animal_head;
}

/* Model results are ordered by horizontal position on an upright face.
 * Photographer view: image-left is index zero. */
static inline unsigned focus_eye_landmark(int mode)
{
    return mode == focus_yunet_left_eye ? 0u : 1u;
}

#endif
