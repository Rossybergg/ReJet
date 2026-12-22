/* Photo mode's free camera (photokit.h). */
#include "photokit.h"

#include <math.h>
#include <stdio.h>

void photokit_begin(PhotoCam *c, const float eye[3], const float target[3])
{
    float dx = target[0] - eye[0], dy = target[1] - eye[1], dz = target[2] - eye[2];
    float flat = sqrtf(dx * dx + dz * dz);
    c->eye[0] = eye[0], c->eye[1] = eye[1], c->eye[2] = eye[2];
    c->heading = flat > 1e-4f ? atan2f(dx, dz) : 0.0f;
    c->pitch = atan2f(dy, flat > 1e-4f ? flat : 1e-4f);
    if (c->pitch > PHOTO_PITCH_MAX)
        c->pitch = PHOTO_PITCH_MAX;
    if (c->pitch < -PHOTO_PITCH_MAX)
        c->pitch = -PHOTO_PITCH_MAX;
}

void photokit_step(PhotoCam *c, const PhotoInput *in, const float centre[3])
{
    const float pi = 3.14159265f;
    float speed = PHOTO_SPEED * (in->fast ? PHOTO_FAST : 1.0f), s, k;
    float off[3], d;
    c->heading += in->look_x * PHOTO_TURN;
    if (c->heading > pi)
        c->heading -= 2 * pi;
    if (c->heading < -pi)
        c->heading += 2 * pi;
    c->pitch += in->look_y * PHOTO_TURN;
    if (c->pitch > PHOTO_PITCH_MAX)
        c->pitch = PHOTO_PITCH_MAX;
    if (c->pitch < -PHOTO_PITCH_MAX)
        c->pitch = -PHOTO_PITCH_MAX;
    s = sinf(c->heading), k = cosf(c->heading);
    /* forward (s, 0, k); right (k, 0, -s) */
    c->eye[0] += (s * in->move_y + k * in->move_x) * speed;
    c->eye[2] += (k * in->move_y - s * in->move_x) * speed;
    c->eye[1] += in->rise * speed;
    for (int i = 0; i < 3; i++)
        off[i] = c->eye[i] - centre[i];
    d = sqrtf(off[0] * off[0] + off[1] * off[1] + off[2] * off[2]);
    if (d > PHOTO_RANGE) /* back onto the edge of the range */
        for (int i = 0; i < 3; i++)
            c->eye[i] = centre[i] + off[i] * (PHOTO_RANGE / d);
}

void photokit_target(const PhotoCam *c, float out[3])
{
    float flat = cosf(c->pitch) * PHOTO_LOOK_AHEAD;
    out[0] = c->eye[0] + sinf(c->heading) * flat;
    out[1] = c->eye[1] + sinf(c->pitch) * PHOTO_LOOK_AHEAD;
    out[2] = c->eye[2] + cosf(c->heading) * flat;
}

float photokit_stick(short raw, short dead)
{
    float v = raw < 0 ? (float)raw / 32768.0f : (float)raw / 32767.0f, dz = (float)dead / 32767.0f;
    if (v > dz)
        return (v - dz) / (1.0f - dz);
    if (v < -dz)
        return (v + dz) / (1.0f - dz);
    return 0.0f;
}

static const char *const ROW_NAMES[PHOTO_ROWS] = {"Field of view", "Roll", "Lens", "Filter", "Vignette"};
static const char *const LENS_NAMES[PHOTO_LENSES] = {"Normal", "Wide", "Fisheye"};
static const char *const FILTER_NAMES[PHOTO_FILTERS] = {"None", "Vivid", "Black and white", "Noir", "Sepia",
                                                        "Cyan", "Faded"};

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

static int wrapi(int v, int n)
{
    return ((v % n) + n) % n;
}

void photokit_change(PhotoLook *l, int row, int dir)
{
    switch (row) {
    case PHOTO_ROW_FOV: l->fov = clampi(l->fov + dir, PHOTO_FOV_MIN, PHOTO_FOV_MAX); break;
    case PHOTO_ROW_ROLL: l->roll = clampi(l->roll + dir, -PHOTO_ROLL_MAX, PHOTO_ROLL_MAX); break;
    case PHOTO_ROW_LENS: l->lens = wrapi(l->lens + dir, PHOTO_LENSES); break;
    case PHOTO_ROW_FILTER: l->filter = wrapi(l->filter + dir, PHOTO_FILTERS); break;
    case PHOTO_ROW_VIGNETTE: l->vignette = !l->vignette; break;
    default: break;
    }
}

const char *photokit_row_name(int row)
{
    return row >= 0 && row < PHOTO_ROWS ? ROW_NAMES[row] : "";
}

void photokit_row_value(const PhotoLook *l, int row, float game_fov_deg, char *out, unsigned n)
{
    if (!n)
        return;
    switch (row) {
    case PHOTO_ROW_FOV:
        if (game_fov_deg > 0)
        {
            float deg = game_fov_deg * photokit_fov_scale(l), cap = PHOTO_FOV_LIMIT * 360.0f / 65536.0f;
            snprintf(out, n, "%d\xB0%s", (int)((deg > cap ? cap : deg) + 0.5f), l->fov || l->lens ? "" : " (game)");
        }
        else
            snprintf(out, n, "%d%%", (int)(photokit_fov_scale(l) * 100 + 0.5f));
        break;
    case PHOTO_ROW_ROLL: snprintf(out, n, "%d\xB0", l->roll * PHOTO_ROLL_STEP); break;
    case PHOTO_ROW_LENS: snprintf(out, n, "%s", LENS_NAMES[wrapi(l->lens, PHOTO_LENSES)]); break;
    case PHOTO_ROW_FILTER: snprintf(out, n, "%s", FILTER_NAMES[wrapi(l->filter, PHOTO_FILTERS)]); break;
    case PHOTO_ROW_VIGNETTE: snprintf(out, n, "%s", l->vignette ? "On" : "Off"); break;
    default: out[0] = 0; break;
    }
}

float photokit_fov_scale(const PhotoLook *l)
{
    /* a wide lens shows more of the scene; a fisheye more still, then bends it (the user, 2026-12-22) */
    float lens = l->lens == PHOTO_LENS_WIDE ? 1.3f : l->lens == PHOTO_LENS_FISHEYE ? 1.6f : 1.0f;
    return (1.0f + (float)l->fov * PHOTO_FOV_STEP) * lens;
}

int photokit_needs_pass(const PhotoLook *l)
{
    return l->roll != 0 || l->lens == PHOTO_LENS_FISHEYE || l->filter != PHOTO_FILTER_NONE || l->vignette;
}

float photokit_roll_zoom(float radians, float aspect)
{
    /* the screen's half-size in units of half its height: (aspect, 1); turned, its corners must stay inside */
    float c = fabsf(cosf(radians)), s = fabsf(sinf(radians));
    float need_x = (aspect * c + s) / aspect, need_y = aspect * s + c;
    return need_x > need_y ? need_x : need_y;
}

float photokit_lens_strength(int lens)
{
    /* the middle is enlarged 1 + strength x (aspect^2 + 1) times: 0.25 is about 2x at 16:9 (0.35 was 2.5x and soft) */
    return lens == PHOTO_LENS_FISHEYE ? 0.25f : 0.0f; /* wide is a wider view, unbent */
}
