#ifndef FRONTEND_H
#define FRONTEND_H
#include <SDL.h>
#include <stdint.h>
int  fe_init(const char *game_dir);
void fe_present(const uint32_t *px256x224);         /* NULL = redraw the last frame */
int  fe_host_key(SDL_Scancode s, SDL_Keycode sym, int mod, int down);
void fe_event(const SDL_Event *e);
int  fe_menu_open(void);
int  fe_quit_requested(void);
void fe_shutdown(void);
void fe_set_icon(SDL_Window *w);                    /* icon.c */
#endif
