/*
 * niri-displays: drag-and-drop monitor position editor for niri
 *
 * Build: gcc niri-displays.c -o niri-displays -lraylib -lm
 * Run:   ./niri-displays
 *
 * Add to ~/.config/niri/config.kdl:
 *   include "~/.config/niri/displays.kdl"
 *
 * Float the window by adding to your niri config:
 *   window-rule {
 *       match app-id="niri-displays"
 *       open-floating true
 *   }
 */

#include "raylib.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_OUTPUTS 8
#define MAX_NAME_LEN 20
#define CANVAS_PAD 40
#define BUTTON_H 34
#define BOTTOM_BAR 56

typedef struct
{
    char name[MAX_NAME_LEN];
    char connector[64];
    int log_x, log_y;
    int log_w, log_h;
    float cx, cy;
    bool dragging;
    float drag_ox, drag_oy;
} Output;

static Output outputs[MAX_OUTPUTS];
static int n_outputs = 0;
static Font gfont;

void
parse_niri_outputs(void)
{
    FILE* fp = popen("niri msg outputs", "r");
    if (!fp)
        return;

    char line[512];
    Output* cur = NULL;

    while (fgets(line, sizeof(line), fp)) {
        if (strncmp(line, " Output \"", 9) == 0 ||
            strncmp(line, "Output \"", 8) == 0) {
            if (n_outputs >= MAX_OUTPUTS)
                continue;
            cur = &outputs[n_outputs++];
            memset(cur, 0, sizeof(*cur));

            char* q1 = strchr(line, '"');
            char* q2 = q1 ? strchr(q1 + 1, '"') : NULL;
            if (q1 && q2) {
                int len = (int)(q2 - q1 - 1);
                if (len >= MAX_NAME_LEN)
                    len = MAX_NAME_LEN - 1;
                strncpy(cur->name, q1 + 1, len);
                cur->name[len] = '\0';
            }
            char* p1 = strchr(line, '(');
            char* p2 = p1 ? strchr(p1, ')') : NULL;
            if (p1 && p2) {
                int len = (int)(p2 - p1 - 1);
                if (len >= 64)
                    len = 63;
                strncpy(cur->connector, p1 + 1, len);
                cur->connector[len] = '\0';
            }
        }
        if (!cur)
            continue;

        int x, y;
        if (sscanf(line, "   Logical position: %d, %d", &x, &y) == 2) {
            cur->log_x = x;
            cur->log_y = y;
        }

        char sizestr[64] = { 0 };
        if (sscanf(line, "   Logical size: %63s", sizestr) == 1)
            sscanf(sizestr, "%dx%d", &cur->log_w, &cur->log_h);
    }
    pclose(fp);
}

typedef struct
{
    float scale, ox, oy;
} View;

View
compute_view(int cw, int ch)
{
    if (n_outputs == 0)
        return (View){ 1, 0, 0 };

    int x0 = outputs[0].log_x, y0 = outputs[0].log_y;
    int x1 = x0 + outputs[0].log_w, y1 = y0 + outputs[0].log_h;
    for (int i = 1; i < n_outputs; i++) {
        if (outputs[i].log_x < x0)
            x0 = outputs[i].log_x;
        if (outputs[i].log_y < y0)
            y0 = outputs[i].log_y;
        if (outputs[i].log_x + outputs[i].log_w > x1)
            x1 = outputs[i].log_x + outputs[i].log_w;
        if (outputs[i].log_y + outputs[i].log_h > y1)
            y1 = outputs[i].log_y + outputs[i].log_h;
    }
    float tw = x1 - x0, th = y1 - y0;
    if (tw < 1)
        tw = 1;
    if (th < 1)
        th = 1;

    float sx = (cw - CANVAS_PAD * 2) / tw;
    float sy = (ch - CANVAS_PAD * 2) / th;
    float s = sx < sy ? sx : sy;
    if (s > 0.3f)
        s = 0.3f;

    float ox = CANVAS_PAD - x0 * s + (cw - CANVAS_PAD * 2 - tw * s) / 2.0f;
    float oy = CANVAS_PAD - y0 * s + (ch - CANVAS_PAD * 2 - th * s) / 2.0f;
    return (View){ s, ox, oy };
}

void
outputs_to_canvas(View v)
{
    for (int i = 0; i < n_outputs; i++) {
        outputs[i].cx = outputs[i].log_x * v.scale + v.ox;
        outputs[i].cy = outputs[i].log_y * v.scale + v.oy;
    }
}

void
canvas_to_outputs(View v)
{
    for (int i = 0; i < n_outputs; i++) {
        outputs[i].log_x = (int)roundf((outputs[i].cx - v.ox) / v.scale);
        outputs[i].log_y = (int)roundf((outputs[i].cy - v.oy) / v.scale);
    }
}

void
snap_to_others(int idx, View v)
{
    Output* a = &outputs[idx];
    float snap = 14.0f;
    float bx = 1e9f, by = 1e9f, sx = 0, sy = 0;
    bool gx = false, gy = false;

    for (int i = 0; i < n_outputs; i++) {
        if (i == idx)
            continue;
        Output* b = &outputs[i];
        float bw = b->log_w * v.scale, bh = b->log_h * v.scale;
        float aw = a->log_w * v.scale, ah = a->log_h * v.scale;

        float ex[] = { b->cx, b->cx + bw, b->cx - aw, b->cx + bw - aw };
        for (int j = 0; j < 4; j++) {
            float d = fabsf(a->cx - ex[j]);
            if (d < snap && d < bx) {
                bx = d;
                sx = ex[j];
                gx = true;
            }
        }
        float ey[] = { b->cy, b->cy + bh, b->cy - ah, b->cy + bh - ah };
        for (int j = 0; j < 4; j++) {
            float d = fabsf(a->cy - ey[j]);
            if (d < snap && d < by) {
                by = d;
                sy = ey[j];
                gy = true;
            }
        }
    }
    if (gx)
        a->cx = sx;
    if (gy)
        a->cy = sy;
}

void
write_kdl(void)
{
    char path[512];
    snprintf(
      path, sizeof(path), "%s/.config/niri/displays.kdl", getenv("HOME"));
    FILE* f = fopen(path, "w");
    if (!f) {
        fprintf(stderr, "Cannot write %s\n", path);
        return;
    }

    fprintf(f, "// Generated by niri-displays\n\n");
    for (int i = 0; i < n_outputs; i++) {
        fprintf(f, "output \"%s\" {\n", outputs[i].connector);
        fprintf(f, "    scale 1\n");
        fprintf(
          f, "    position x=%d y=%d\n", outputs[i].log_x, outputs[i].log_y);
        fprintf(f, "}\n");
        if (i < n_outputs - 1)
            fprintf(f, "\n");
    }
    fclose(f);
    system("niri msg reload-config 2>/dev/null || true");
}

static Color BG = { 18, 18, 18, 255 };
static Color CANVAS = { 26, 26, 26, 255 };
static Color MONFILL = { 48, 48, 48, 255 };
static Color MONBORD = { 85, 85, 85, 255 };
static Color MONDRAG = { 62, 62, 62, 255 };
static Color MONBORDD = { 210, 210, 210, 255 };
static Color COL_WHITE = { 230, 230, 230, 255 };
static Color COL_DIM = { 110, 110, 110, 255 };
static Color BTNBG = { 42, 42, 42, 255 };
static Color BTNHOV = { 62, 62, 62, 255 };

void
dtf(const char* s, float x, float y, int sz, Color c)
{
    DrawTextEx(gfont, s, (Vector2){ x, y }, sz, 1, c);
}
int
mtf(const char* s, int sz)
{
    return (int)MeasureTextEx(gfont, s, sz, 1).x;
}

bool
button(const char* label, int x, int y, int w, int h)
{
    Rectangle r = { x, y, w, h };
    bool hov = CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRec(r, hov ? BTNHOV : BTNBG);
    DrawRectangleLinesEx(r, 1, MONBORD);
    dtf(label,
        x + (w - mtf(label, 20)) / 2.0f,
        y + (h - 20) / 2.0f,
        20,
        COL_WHITE);
    return hov && IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
}

Font
load_font(void)
{
    FILE* fp =
      popen("fc-match --format='%{file}' 'sans:fontformat=TrueType'", "r");
    char path[512] = { 0 };
    if (fp) {
        fgets(path, sizeof(path), fp);
        pclose(fp);
    }

    if (path[0]) {
        Font f = LoadFontEx(path, 64, NULL, 0); // load at 2x
        if (f.texture.id != 0) {
            SetTextureFilter(f.texture, TEXTURE_FILTER_BILINEAR);
            return f;
        }
    }
    return GetFontDefault();
}

int
main(void)
{
    parse_niri_outputs();
    if (n_outputs == 0) {
        fprintf(stderr, "no outputs found, is niri running?\n");
        return 1;
    }

    SetConfigFlags(FLAG_WINDOW_RESIZABLE | FLAG_MSAA_4X_HINT);
    InitWindow(860, 540, "niri-displays");
    SetWindowMinSize(400, 280);
    SetTargetFPS(60);
    gfont = load_font();

    int canvas_h = GetScreenHeight() - BOTTOM_BAR;
    View v = compute_view(GetScreenWidth(), canvas_h);
    outputs_to_canvas(v);

    bool saved = false;
    float saved_t = 0;

    while (!WindowShouldClose()) {
        int W = GetScreenWidth();
        int H = GetScreenHeight();
        canvas_h = H - BOTTOM_BAR;

        Vector2 mouse = GetMousePosition();

        if (IsWindowResized()) {
            canvas_to_outputs(v);
            v = compute_view(W, canvas_h);
            outputs_to_canvas(v);
        }

        for (int i = 0; i < n_outputs; i++) {
            float cw = outputs[i].log_w * v.scale;
            float ch = outputs[i].log_h * v.scale;
            Rectangle r = { outputs[i].cx, outputs[i].cy, cw, ch };

            if (!outputs[i].dragging &&
                IsMouseButtonPressed(MOUSE_LEFT_BUTTON) &&
                CheckCollisionPointRec(mouse, r)) {
                if (i != n_outputs - 1) {
                    Output tmp = outputs[i];
                    outputs[i] = outputs[n_outputs - 1];
                    outputs[n_outputs - 1] = tmp;
                    i = n_outputs - 1;
                }
                outputs[i].dragging = true;
                outputs[i].drag_ox = mouse.x - outputs[i].cx;
                outputs[i].drag_oy = mouse.y - outputs[i].cy;
            }

            if (outputs[i].dragging) {
                outputs[i].cx = mouse.x - outputs[i].drag_ox;
                outputs[i].cy = mouse.y - outputs[i].drag_oy;
                snap_to_others(i, v);

                if (IsMouseButtonReleased(MOUSE_LEFT_BUTTON)) {
                    outputs[i].dragging = false;
                    canvas_to_outputs(v);
                    v = compute_view(W, canvas_h);
                    outputs_to_canvas(v);
                }
            }
        }

        if (saved) {
            saved_t -= GetFrameTime();
            if (saved_t <= 0)
                saved = false;
        }

        BeginDrawing();
        ClearBackground(BG);
        DrawRectangle(0, 0, W, canvas_h, CANVAS);

        for (int i = 0; i < n_outputs; i++) {
            float cw = outputs[i].log_w * v.scale;
            float ch = outputs[i].log_h * v.scale;
            bool drag = outputs[i].dragging;
            float x = outputs[i].cx, y = outputs[i].cy;

            DrawRectangle(x, y, cw, ch, drag ? MONDRAG : MONFILL);
            DrawRectangleLinesEx((Rectangle){ x, y, cw, ch },
                                 drag ? 2 : 1,
                                 drag ? MONBORDD : MONBORD);

            dtf(outputs[i].connector, x + 8, y + 8, 20, COL_DIM);

            char nm[MAX_NAME_LEN];
            strncpy(nm, outputs[i].name, MAX_NAME_LEN - 1);
            nm[MAX_NAME_LEN - 1] = '\0';
            while (mtf(nm, 13) > (int)cw - 16 && strlen(nm) > 4)
                nm[strlen(nm) - 1] = '\0';
            dtf(nm,
                x + (cw - mtf(nm, 20)) / 2.0f,
                y + ch / 2.0f - 7,
                20,
                COL_WHITE);

            char res[32];
            snprintf(
              res, sizeof(res), "%dx%d", outputs[i].log_w, outputs[i].log_h);
            dtf(res, x + (cw - mtf(res, 20)) / 2.0f, y + ch - 22, 20, COL_DIM);

            char pos[32];
            snprintf(
              pos, sizeof(pos), "%d,%d", outputs[i].log_x, outputs[i].log_y);
            dtf(pos, x + 4, y + ch - 22, 20, COL_DIM);
        }

        DrawRectangle(0, canvas_h, W, BOTTOM_BAR, BG);
        DrawLine(0, canvas_h, W, canvas_h, MONBORD);

        int by = canvas_h + (BOTTOM_BAR - BUTTON_H) / 2;

        if (button("apply & save", W - 140, by, 122, BUTTON_H)) {
            canvas_to_outputs(v);
            write_kdl();
            saved = true;
            saved_t = 2.5f;
        }

        if (saved)
            dtf("saved.", W - 270, by + (BUTTON_H - 20) / 2.0f, 20, COL_DIM);

        dtf("drag to position",
            12,
            by + (BUTTON_H - 12) / 2.0f,
            18,
            COL_DIM);

        EndDrawing();
    }

    UnloadFont(gfont);
    CloseWindow();
    return 0;
}
