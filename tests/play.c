#include "engine.h"
#include "generated.h"
#include "hud.h"
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SCREEN_W 320
#define SCREEN_H 240
#define VIEW_Y 0
#define VIEW_H_DST 208
#define STBAR_Y 208
#define SCALE 3
#define WIN_W (SCREEN_W * SCALE)
#define WIN_H (SCREEN_H * SCALE)

static uint8_t *read_file(const char *path, unsigned *size) {
    FILE *f = fopen(path, "rb");
    if (!f) {
        perror(path);
        exit(1);
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        perror(path);
        fclose(f);
        exit(1);
    }
    long length = ftell(f);
    if (length < 0 || fseek(f, 0, SEEK_SET) != 0) {
        perror(path);
        fclose(f);
        exit(1);
    }
    uint8_t *data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, f) != (size_t)length) {
        fprintf(stderr, "Unable to read %s\n", path);
        free(data);
        fclose(f);
        exit(1);
    }
    fclose(f);
    *size = (unsigned)length;
    return data;
}

static uint8_t poll_input(const Uint8 *keys, bool mouse_fire) {
    uint8_t result = 0;
    if (keys[SDL_SCANCODE_UP] || keys[SDL_SCANCODE_W]) result |= INPUT_FORWARD;
    if (keys[SDL_SCANCODE_DOWN] || keys[SDL_SCANCODE_S]) result |= INPUT_BACK;
    if (keys[SDL_SCANCODE_LEFT] || keys[SDL_SCANCODE_A]) result |= INPUT_LEFT;
    if (keys[SDL_SCANCODE_RIGHT] || keys[SDL_SCANCODE_D]) result |= INPUT_RIGHT;
    if (mouse_fire || keys[SDL_SCANCODE_SPACE] || keys[SDL_SCANCODE_RETURN] ||
        keys[SDL_SCANCODE_F] || keys[SDL_SCANCODE_LCTRL] || keys[SDL_SCANCODE_RCTRL] ||
        keys[SDL_SCANCODE_Z]) result |= INPUT_FIRE;
    if (keys[SDL_SCANCODE_E] || keys[SDL_SCANCODE_U]) result |= INPUT_USE;
    if (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]) result |= INPUT_RUN;
    if (keys[SDL_SCANCODE_LALT] || keys[SDL_SCANCODE_RALT]) result |= INPUT_STRAFE;
    return result;
}

static const uint8_t font5x7[41][7] = {
    {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
    {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
    {14,17,16,23,17,17,14},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
    {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
    {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
    {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
    {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
    {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
    {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
    {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
    {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
    {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
    {14,17,17,15,1,1,14},{0,0,0,31,0,0,0},{0,4,4,0,4,4,0},
    {0,0,0,0,0,0,0},{0,0,0,0,0,0,0},{0,0,0,0,0,0,0}
};

static const uint8_t *text_glyph(char c) {
    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return font5x7[c - 'A'];
    if (c >= '0' && c <= '9') return font5x7[26 + c - '0'];
    if (c == '-') return font5x7[36];
    if (c == ':') return font5x7[37];
    return font5x7[38];
}

static void draw_text(uint8_t *pixels, const char *text, int x, int y) {
    for (const char *c = text; *c; ++c, x += 6) {
        const uint8_t *glyph = text_glyph(*c);
        for (int gy = 0; gy < 7; ++gy) {
            for (int gx = 0; gx < 5; ++gx) {
                int px = x + gx, py = y + gy;
                if ((glyph[gy] & (1u << (4 - gx))) && px >= 0 && px < SCREEN_W &&
                    py >= 0 && py < SCREEN_H)
                    pixels[py * SCREEN_W + px] = 4;
            }
        }
    }
}

static void blit_trans(uint8_t *pixels, const uint8_t *src, int dx, int dy,
                       int w, int h, int stride) {
    for (int y = 0; y < h; ++y) {
        uint8_t *dst = pixels + (dy + y) * SCREEN_W + dx;
        const uint8_t *line = src + y * stride;
        for (int x = 0; x < w; ++x)
            if (line[x] != 255) dst[x] = line[x];
    }
}

static void draw_stt(uint8_t *pixels, int value, int x, int y, bool percent) {
    char digits[4];
    int count = 0;
    if (value < 0) value = 0;
    if (value > 999) value = 999;
    if (value >= 100) digits[count++] = (char)('0' + value / 100);
    if (value >= 10) digits[count++] = (char)('0' + (value / 10) % 10);
    digits[count++] = (char)('0' + value % 10);
    if (percent) blit_trans(pixels, stt_digits[10], x, y, stt_w[10], STT_H, STT_W);
    for (int i = count - 1; i >= 0; --i) {
        int digit = digits[i] - '0';
        int width = stt_w[digit];
        x -= width;
        blit_trans(pixels, stt_digits[digit], x, y, width, STT_H, STT_W);
    }
}

static void draw_sty(uint8_t *pixels, int value, int x, int y) {
    char digits[4];
    int count = 0;
    if (value < 0) value = 0;
    if (value > 999) value = 999;
    if (value >= 100) digits[count++] = (char)('0' + value / 100);
    if (value >= 10) digits[count++] = (char)('0' + (value / 10) % 10);
    digits[count++] = (char)('0' + value % 10);
    for (int i = count - 1; i >= 0; --i) {
        int digit = digits[i] - '0';
        int width = sty_w[digit];
        x -= width;
        blit_trans(pixels, sty_digits[digit], x, y, width, STY_H, STY_W);
    }
}

static unsigned face_index(void) {
    if (player.dead) return 5;
    if (player.damage) return 6;
    int health = player.health > 100 ? 100 : player.health;
    unsigned pain = health <= 0 ? 4u : (unsigned)((100 - health) * 5 / 100);
    return pain > 4 ? 4 : pain;
}

static void draw_status(uint8_t *pixels) {
    memcpy(pixels + STBAR_Y * SCREEN_W, stbar, STBAR_W * STBAR_H);
    draw_stt(pixels, player.ammo, ST_AMMO_X, STBAR_Y + ST_NUM_Y, false);
    draw_stt(pixels, player.health, ST_HEALTH_X, STBAR_Y + ST_NUM_Y, true);
    draw_stt(pixels, player.armor, ST_ARMOR_X, STBAR_Y + ST_NUM_Y, true);
    blit_trans(pixels, st_faces[face_index()], ST_FACE_X, STBAR_Y + ST_FACE_Y,
               FACE_W, FACE_H, FACE_W);
    draw_sty(pixels, player.ammo, ST_AMMO0_X, STBAR_Y + ST_AMMO0_Y);
    draw_sty(pixels, 200, ST_MAXAMMO0_X, STBAR_Y + ST_AMMO0_Y);
    draw_sty(pixels, 0, ST_AMMO0_X, STBAR_Y + ST_AMMO1_Y);
    draw_sty(pixels, 50, ST_MAXAMMO0_X, STBAR_Y + ST_AMMO1_Y);
    draw_sty(pixels, 0, ST_AMMO0_X, STBAR_Y + ST_AMMO2_Y);
    draw_sty(pixels, 50, ST_MAXAMMO0_X, STBAR_Y + ST_AMMO2_Y);
    draw_sty(pixels, 0, ST_AMMO0_X, STBAR_Y + ST_AMMO3_Y);
    draw_sty(pixels, 300, ST_MAXAMMO0_X, STBAR_Y + ST_AMMO3_Y);
}

static void draw_line(uint8_t *pixels, int x0, int y0, int x1, int y1, uint8_t color) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        if (x0 >= 0 && x0 < SCREEN_W && y0 >= VIEW_Y && y0 < STBAR_Y)
            pixels[y0 * SCREEN_W + x0] = color;
        if (x0 == x1 && y0 == y1) break;
        int twice_error = 2 * error;
        if (twice_error >= dy) { error += dy; x0 += sx; }
        if (twice_error <= dx) { error += dx; y0 += sy; }
    }
}

static void draw_automap(uint8_t *pixels) {
    int px = (int)(player.x / 256), py = (int)(player.y / 256);
    int cx = SCREEN_W / 2, cy = VIEW_Y + VIEW_H_DST / 2;
    for (unsigned i = 0; i < NUM_LINES; ++i) {
        const Line *line = &map_lines[i];
        const Vertex *a = &map_vertices[line->v1], *b = &map_vertices[line->v2];
        uint8_t color = line->side[1] == 65535u ? 176 : 96;
        draw_line(pixels, cx + (a->x - px) / 16, cy - (a->y - py) / 16,
                  cx + (b->x - px) / 16, cy - (b->y - py) / 16, color);
    }
    for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x)
            if (x * x + y * y <= 4)
                pixels[(cy + y) * SCREEN_W + cx + x] = 4;
    int c = sine_table[(player.angle + 256) & 1023];
    int s = sine_table[player.angle & 1023];
    draw_line(pixels, cx, cy, cx + c / 32, cy - s / 32, 4);
}

static void draw_frame(uint8_t *pixels, bool showmap, bool paused,
                       unsigned fps, unsigned render_ms) {
    memset(pixels, 0, SCREEN_W * SCREEN_H);
    if (showmap) {
        draw_automap(pixels);
    } else {
        for (int y = 0; y < VIEW_H_DST; ++y) {
            int src_y = y * VIEW_H / VIEW_H_DST;
            const uint8_t *src = framebuffer + src_y * VIEW_W;
            uint8_t *dst = pixels + (VIEW_Y + y) * SCREEN_W;
            for (int x = 0; x < SCREEN_W; ++x)
                dst[x] = src[x * VIEW_W / SCREEN_W];
        }
    }
    draw_status(pixels);
    char line[40];
    snprintf(line, sizeof(line), "E1M1 %uFPS %ums %s", fps, render_ms,
             player.wireframe ? "WIRE" : player.texture_planes ? "TEX" : "FAST");
    draw_text(pixels, line, 4, 198);
    if (paused) draw_text(pixels, "PAUSED", 136, VIEW_Y + 90);
    if (player.dead) draw_text(pixels, "YOU DIED - ZOOM RESTART", 64, VIEW_Y + 90);
    else if (player.exited) draw_text(pixels, "E1M1 EXIT - ZOOM RESTART", 64, VIEW_Y + 90);
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    unsigned length, sizes[NUM_BANKS];
    uint8_t *map = read_file("build/D84MAP.bin", &length);
    const uint8_t *banks[NUM_BANKS];
    for (unsigned i = 0; i < NUM_BANKS; ++i) {
        char path[64];
        snprintf(path, sizeof(path), "build/D84T%u.bin", i);
        banks[i] = read_file(path, &sizes[i]);
    }
    if (!engine_init(map, length, banks, sizes)) {
        fprintf(stderr, "engine_init failed (rebuild assets?)\n");
        return 1;
    }
    render_detail = 2;
    player.texture_planes = false;

    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    SDL_Window *window = SDL_CreateWindow("Doom84 SDL", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED, WIN_W, WIN_H, 0);
    if (!window) {
        fprintf(stderr, "SDL_CreateWindow: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1,
        SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!renderer) renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        fprintf(stderr, "SDL_CreateRenderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_Texture *texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_RGB24,
        SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H);
    if (!texture) {
        fprintf(stderr, "SDL_CreateTexture: %s\n", SDL_GetError());
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "0");
    SDL_RenderSetLogicalSize(renderer, SCREEN_W, SCREEN_H);
    printf("Controls: WASD/arrows move | Space/click fire | E use | Shift run | Alt strafe | G automap | T render mode | R detail | Tab pause | F5 restart | Esc quit\n");

    static uint8_t screen_pixels[SCREEN_W * SCREEN_H];
    bool running = true, paused = false, showmap = false, mouse_fire = false;
    unsigned fps_frames = 0, fps = 0, render_ms = 0;
    Uint32 last_tick = SDL_GetTicks(), fps_start = last_tick, accumulator = 0;
    while (running) {
        Uint32 frame_start = SDL_GetTicks();
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_QUIT) running = false;
            if (event.type == SDL_MOUSEBUTTONDOWN && event.button.button == SDL_BUTTON_LEFT)
                mouse_fire = true;
            if (event.type == SDL_MOUSEBUTTONUP && event.button.button == SDL_BUTTON_LEFT)
                mouse_fire = false;
            if (event.type == SDL_KEYDOWN && !event.key.repeat) {
                SDL_Keycode key = event.key.keysym.sym;
                if (key == SDLK_ESCAPE) running = false;
                if (key == SDLK_TAB) paused = !paused;
                if (key == SDLK_g) showmap = !showmap;
                if (key == SDLK_t) {
                    if (player.wireframe) {
                        player.wireframe = false;
                        player.texture_planes = false;
                    } else if (!player.texture_planes) {
                        player.texture_planes = true;
                    } else {
                        player.texture_planes = false;
                        player.wireframe = true;
                    }
                }
                if (key == SDLK_r)
                    render_detail = render_detail == 2 ? 3 : render_detail == 3 ? 4 : render_detail == 4 ? 1 : 2;
                if (key == SDLK_F5) {
                    bool textured = player.texture_planes, wireframe = player.wireframe;
                    engine_reset();
                    player.texture_planes = textured;
                    player.wireframe = wireframe;
                }
            }
        }

        Uint32 now = SDL_GetTicks();
        Uint32 elapsed = now - last_tick;
        last_tick = now;
        accumulator += elapsed;
        if (accumulator > 4 * (1000 / 35)) accumulator = 4 * (1000 / 35);
        uint8_t input = poll_input(SDL_GetKeyboardState(NULL), mouse_fire);
        while (accumulator >= 1000 / 35) {
            if (!paused && !showmap) engine_tick(input);
            accumulator -= 1000 / 35;
        }

        Uint32 render_start = SDL_GetTicks();
        if (!showmap) engine_render();
        render_ms = showmap ? 0 : SDL_GetTicks() - render_start;
        draw_frame(screen_pixels, showmap, paused, fps, render_ms);

        void *texture_pixels;
        int pitch;
        if (SDL_LockTexture(texture, NULL, &texture_pixels, &pitch) != 0) {
            fprintf(stderr, "SDL_LockTexture: %s\n", SDL_GetError());
            break;
        }
        uint8_t *dst = (uint8_t *)texture_pixels;
        for (int y = 0; y < SCREEN_H; ++y) {
            uint8_t *row = dst + y * pitch;
            const uint8_t *src = screen_pixels + y * SCREEN_W;
            for (int x = 0; x < SCREEN_W; ++x) {
                const uint8_t *color = map_palette + src[x] * 3;
                row[x * 3] = color[0];
                row[x * 3 + 1] = color[1];
                row[x * 3 + 2] = color[2];
            }
        }
        SDL_UnlockTexture(texture);
        SDL_RenderClear(renderer);
        SDL_RenderCopy(renderer, texture, NULL, NULL);
        SDL_RenderPresent(renderer);

        ++fps_frames;
        Uint32 fps_now = SDL_GetTicks();
        if (fps_now - fps_start >= 1000) {
            fps = fps_frames * 1000 / (fps_now - fps_start);
            fps_frames = 0;
            fps_start = fps_now;
        }
        Uint32 frame_time = SDL_GetTicks() - frame_start;
        if (frame_time < 1000 / 35) SDL_Delay(1000 / 35 - frame_time);
    }

    SDL_DestroyTexture(texture);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    free(map);
    for (unsigned i = 0; i < NUM_BANKS; ++i) free((void *)banks[i]);
    return 0;
}
