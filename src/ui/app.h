#ifndef KINDC_UI_APP_H
#define KINDC_UI_APP_H

#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>

#include "core/store.h"

typedef struct {
    const char *name;
    SDL_Color paper;
    SDL_Color ink;
    SDL_Color bar;
    SDL_Color text;
    SDL_Color dim;
    SDL_Color accent;
    SDL_Color line;
    SDL_Color select;
    SDL_Color canvas;
    SDL_Color side;
    SDL_Color pill;
    SDL_Color card;
} Theme;

#define THEME_COUNT 4
extern const Theme THEMES[THEME_COUNT];
extern const SDL_Color HL_RGB[HL_COLORS];
extern const char *const HL_NAMES[HL_COLORS];

typedef struct View {
    const char *name;
    void (*enter)(void);
    void (*leave)(void);
    void (*event)(const SDL_Event *e);
    void (*draw)(void);
    int (*idle)(void);
    void (*tick)(void);
    void (*resize)(void);
} View;

typedef struct {
    SDL_Window *win;
    SDL_Renderer *ren;
    TTF_Font *f_small;
    TTF_Font *f_small_bold;
    TTF_Font *f_normal;
    TTF_Font *f_bold;
    TTF_Font *f_large;
    TTF_Font *f_title;
    int w, h;
    float s;
    float ms;
    int running;
    int dirty;
    int fullscreen;
    const View *view;
    char toast[256];
    Uint32 toast_until;
    Uint32 last_input;
} App;

extern App app;
extern const View LIBRARY_VIEW;
extern const View READER_VIEW;

void app_switch(const View *v);
void app_redraw(void);

static inline int S(float v)
{
    return (int)(v * app.s + 0.5f);
}

static inline const Theme *theme(void)
{
    return &THEMES[db.set.theme];
}

#endif
