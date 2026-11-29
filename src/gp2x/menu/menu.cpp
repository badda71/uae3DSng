#include<stdio.h>
#include<stdlib.h>
#include<string.h>
#include "sysconfig.h"
#include "sysdeps.h"
#include "config.h"
#include "menu.h"

#include <SDL.h>
#include <SDL_image.h>
#include "uae.h"
#include "options.h"
#include "zfile.h"
#include "sound.h"
#include <png.h>
#include "fade.h"
#include "xwin.h"
#ifdef __3DS__
#include "video3ds.h"
#include "rpt.h"
#endif

#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
#include <SDL_gp2x.h>
#endif

#ifdef USE_SDL2
#include "sdl2_to_sdl1.h"
#endif

#if defined(__PSP2__) // NOT __SWITCH__
#include "psp2_shader.h"
#include "vita2d_fbo/includes/vita2d.h"
extern PSP2Shader *shader;
extern int mainMenu_shader;
#ifndef PRIVATE_HWDATA
#define PRIVATE_HWDATA
typedef struct private_hwdata {
	vita2d_texture *texture;
	SDL_Rect dst;
} private_hwdata;
#endif //PRIVATE_HWDATA
#endif

extern int mainMenu_background;
extern int mainMenu_font;
extern int bReloadKickstart;

#ifdef USE_GUICHAN
extern int mainMenu_displayHires;
extern int visibleAreaWidth;
extern int mainMenu_displayedLines;
#endif

SDL_Surface *current_screenshot = NULL;

#define VIDEO_FLAGS_INIT SDL_SWSURFACE|SDL_FULLSCREEN
#ifdef ANDROIDSDL
#define VIDEO_FLAGS VIDEO_FLAGS_INIT
#else
#define VIDEO_FLAGS VIDEO_FLAGS_INIT | SDL_DOUBLEBUF
#endif
SDL_Surface *text_screen=NULL, *text_image_0, *text_image_1, *text_image_2, *text_background_0, *text_background_1, *text_window_background, *window_screen;

static Uint32 menu_inv_color=0, menu_win0_color=0, menu_win1_color=0;
static Uint32 menu_barra0_color=0, menu_barra1_color=0;
static Uint32 menu_win0_color_base=0, menu_win1_color_base=0;

#ifdef __3DS__
/* ---- menu composition (3DS) ------------------------------------------------------------------------------------------------------
 * The menu code draws into text_screen with coordinates of a MENU_GRID_W wide grid, and it draws the window first. Here text_screen is only
 * a transparent *layer* (colour key magenta) that holds the text; text_flip() puts background, window frame and layer together:
 *  - the window is only as high as the text that was written (win_ext_bottom, see write_text()),
 *  - the whole window (frame + text) is centered on the 400x240 screen, horizontally and vertically.
 * A second text_draw_window() in the same screen (message box) is drawn into the layer as it is. */
static SDL_Surface *menu_layer = NULL;
static Uint32 layer_key = 0;
static int win_set = 0, win_geom = 0, win_popup = 0;
static int win_x = 0, win_y = 0, win_w = 0;
static char win_title[128];
static int win_ih = 0, win_dx = 0, win_dy = 0;
static int win_ext_bottom = 0;
static int fit_x0 = 0, fit_x1 = 0;   /* columns [fit_x0, fit_x1) of the window that text is written into (fit_x1 == 0: none), see fit_text() */
static void window_draw(int x, int y, int w, int ih, const char *title, int dx, int dy);
#endif

void write_text_pos(int x, int y, const char * str);
void write_num(int x, int y, int v);
int menu_msg_pos=330;
int menu_moving=1;
Uint32 menu_msg_time=0x12345678;
int skipintro=1;
int kickstart_warning=0;
int displaying_menu = 1;

#ifdef __PSP2__
int menu_screen_width = 848;
int menu_screen_height = 480;
#define MENU_ZOOM 2
#elif defined(__3DS__)
/* The menu is drawn 1:1 on the 400x240 top screen (like uae3DS): no 2x software stretch, no scaling by the GPU. */
int menu_screen_width = 400;
int menu_screen_height = 240;
#define MENU_ZOOM 1
#else
int menu_screen_width = 854;
int menu_screen_height = 480;
#define MENU_ZOOM 2
#endif

static void obten_colores(void)
{
	FILE *f=fopen(DATA_PREFIX "colors.txt", "rt");
	if (f)
	{
		Uint32 r,g,b;
		fscanf(f,"menu_inv_color=0x%X,0x%X,0x%X\n",&r,&g,&b);
		menu_inv_color=SDL_MapRGB(text_screen->format,r,g,b);
		fscanf(f,"menu_win0_color=0x%X,0x%X,0x%X\n",&r,&g,&b);
		menu_win0_color=SDL_MapRGB(text_screen->format,r,g,b);
		fscanf(f,"menu_win1_color=0x%X,0x%X,0x%X\n",&r,&g,&b);
		menu_win1_color=SDL_MapRGB(text_screen->format,r,g,b);
		fscanf(f,"menu_barra0_color=0x%X,0x%X,0x%X\n",&r,&g,&b);
		menu_barra0_color=SDL_MapRGB(text_screen->format,r,g,b);
		fscanf(f,"menu_barra1_color=0x%X,0x%X,0x%X\n",&r,&g,&b);
		menu_barra1_color=SDL_MapRGB(text_screen->format,r,g,b);
		fclose(f);
	}
	else
	{
		menu_inv_color=SDL_MapRGB(text_screen->format, 0x20, 0x20, 0x40);
		menu_win0_color=SDL_MapRGB(text_screen->format, 0x10, 0x08, 0x08);
		menu_win1_color=SDL_MapRGB(text_screen->format, 0x20, 0x10, 0x10);
		menu_barra0_color=SDL_MapRGB(text_screen->format, 0x30, 0x20, 0x20);
		menu_barra1_color=SDL_MapRGB(text_screen->format, 0x50, 0x40, 0x40);
	}
	menu_win0_color_base=menu_win0_color;
	menu_win1_color_base=menu_win1_color;
}

#define  systemRedShift      (prSDLScreen->format->Rshift)
#define  systemGreenShift    (prSDLScreen->format->Gshift)
#define  systemBlueShift     (prSDLScreen->format->Bshift)
#define  systemRedMask       (prSDLScreen->format->Rmask)
#define  systemGreenMask     (prSDLScreen->format->Gmask)
#define  systemBlueMask      (prSDLScreen->format->Bmask)

int save_png(SDL_Surface* surface,char *path)
{
  int w = surface->w;
  int h = surface->h;
  unsigned char * pix = (unsigned char *)surface->pixels;
  unsigned char writeBuffer[1024 * 3];
  FILE *f  = fopen(path,"wb");
  if(!f) return 0;
  png_structp png_ptr = png_create_write_struct(PNG_LIBPNG_VER_STRING,
                                                NULL,
                                                NULL,
                                                NULL);
  if(!png_ptr) {
    fclose(f);
    return 0;
  }

  png_infop info_ptr = png_create_info_struct(png_ptr);

  if(!info_ptr) {
    png_destroy_write_struct(&png_ptr,NULL);
    fclose(f);
    return 0;
  }

  png_init_io(png_ptr,f);

  png_set_IHDR(png_ptr,
               info_ptr,
               w,
               h,
               8,
               PNG_COLOR_TYPE_RGB,
               PNG_INTERLACE_NONE,
               PNG_COMPRESSION_TYPE_DEFAULT,
               PNG_FILTER_TYPE_DEFAULT);

  png_write_info(png_ptr,info_ptr);

  unsigned char *b = writeBuffer;

  int sizeX = w;
  int sizeY = h;
  int y;
  int x;

unsigned short *p = (unsigned short *)pix;
for(y = 0; y < sizeY; y++)
{
   for(x = 0; x < sizeX; x++)
   {
     unsigned short v = p[x];

     *b++ = ((v & systemRedMask  ) >> systemRedShift  ) << 3; // R
     *b++ = ((v & systemGreenMask) >> systemGreenShift) << 2; // G
     *b++ = ((v & systemBlueMask ) >> systemBlueShift ) << 3; // B
   }
   p += surface->pitch / 2;
   png_write_row(png_ptr,writeBuffer);
   b = writeBuffer;
}

  png_write_end(png_ptr, info_ptr);

  png_destroy_write_struct(&png_ptr, &info_ptr);

  fclose(f);
  return 1;
}


void CreateScreenshot(int code)
{
	int w, h;

  if(current_screenshot != NULL)
  {
    SDL_FreeSurface(current_screenshot);
    current_screenshot = NULL;
  }

  if (code == SCREENSHOT)
  {
		w=prSDLScreen->w;
		h=prSDLScreen->h;
	}
	else
	{
		w=32;
		h=32;
	}
	
	current_screenshot = SDL_CreateRGBSurface(prSDLScreen->flags,w,h,prSDLScreen->format->BitsPerPixel,prSDLScreen->format->Rmask,prSDLScreen->format->Gmask,prSDLScreen->format->Bmask,prSDLScreen->format->Amask);
	SDL_BlitSurface(prSDLScreen, NULL, current_screenshot, NULL);
}


int save_thumb(int code,char *path)
{
//	CreateScreenshot(code);
	int ret = 0;
	if(current_screenshot != NULL)
	  ret = save_png(current_screenshot, path);
	return ret;
}


void menu_raise(void)
{
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
	int i;
	for(i=80;i>=0;i-=16)
	{
#if !defined(NO_SOUND) && defined(MENU_MUSIC)
		Mix_VolumeMusic(MUSIC_VOLUME-(i<<1));
#endif
		text_draw_background();
		fade16(text_screen,i);
		text_flip();
		SDL_Delay(10);
	}
#endif
}

void menu_unraise(void)
{
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
	int i;
	for(i=0;i<=80;i+=16)
	{
#if !defined(NO_SOUND) && defined(MENU_MUSIC)
		Mix_VolumeMusic(MUSIC_VOLUME-(i<<1));
#endif
		text_draw_background();
		fade16(text_screen,i);
		text_flip();
		SDL_Delay(10);
	}
	text_draw_background();
	text_flip();
	SDL_Delay(10);
#endif
}

static void update_window_color(void)
{
	static int cambio=0;
	static int spin=0;

	Uint8 r,g,b;
	int cambio2=cambio>>3;
	SDL_GetRGB(menu_win0_color_base,text_screen->format,&r,&g,&b);
	if (((int)r)-cambio2>0) r-=cambio2;
	else r=0;
	if (((int)g)-cambio2>0) g-=cambio2;
	else g=0;
	if (((int)b)-cambio2>0) b-=cambio2;
	else b=0;
	menu_win0_color=SDL_MapRGB(text_screen->format,r,g,b);
	SDL_GetRGB(menu_win1_color_base,text_screen->format,&r,&g,&b);
	if (((int)r)-cambio>0) r-=cambio;
	else r=0;
	if (((int)g)-cambio>0) g-=cambio;
	else g=0;
	if (((int)b)-cambio>0) b-=cambio;
	else b=0;
	menu_win1_color=SDL_MapRGB(text_screen->format,r,g,b);
	if (spin)
	{
		if (cambio<=0) spin=0;
		else cambio-=2;

	}
	else
	{
		if (cambio>=24) spin=1;
		else cambio+=2;
	}
}

void text_draw_background()
{
#ifdef __3DS__
	/* a new menu screen: empty text layer, no window yet. The background (romfs:/bg_top.png of uae3DS, 400x240) is drawn by
	 * text_flip(); the window colours are constant (no update_window_color()). */
	if (text_screen == menu_layer && text_screen != NULL) {
		SDL_SetClipRect(text_screen, NULL);
		SDL_FillRect(text_screen, NULL, layer_key);
		win_set = win_geom = win_popup = 0;
		win_ext_bottom = 0;
		fit_x0 = fit_x1 = 0;
	}
	return;
#endif
	static int pos_x=12345678;
	static int pos_y=12345678;
	SDL_Rect r;
	int i,j;
	SDL_Surface *text_background;

if (mainMenu_background==0)
{
	text_background = text_background_0;
	r.x=0;
	r.y=0;
	r.w=text_background->w;
	r.h=text_background->h;
	SDL_BlitSurface(text_background,NULL,text_screen,&r);
}
else
{
	text_background = text_background_1;
	int w=(text_screen->w+text_background->w-1);
	int h=(text_screen->h+text_background->h-1);
	if (menu_moving)
	{
		if (pos_x>=0) 
			pos_x=-640;
		else
			pos_x++;
		if (pos_y>=0)
			pos_y=-480;
		else
			pos_y++;
	}

	for(i=pos_x;i<w;i+=text_background->w)
		for(j=pos_y;j<h;j+=text_background->h)
		{
			r.x=i;
			r.y=j;
			r.w=text_background->w;
			r.h=text_background->h;
			if (r.x + r.w > 0 || r.y + r.h > 0) {
				SDL_BlitSurface(text_background,NULL,text_screen,&r);
			}
		}
};
	if (menu_moving)
		update_window_color();
}

#ifdef __3DS__
#ifdef DIAG3DS
/* menu speed accounting (logged when the menu is left, see menu_log_stats) */
static unsigned menu_st_n;
static unsigned long menu_st_compose, menu_st_flip, menu_st_loop, menu_st_loop_max, menu_st_prev;

void menu_log_stats(void)
{
	if (menu_st_n)
		write_log("menu: %u flips, one pass (text drawing + input + compose + flip) avg %lu max %lu us, of which compose %lu us, SDL_Flip %lu us\n",
			menu_st_n, menu_st_loop / menu_st_n, menu_st_loop_max, menu_st_compose / menu_st_n, menu_st_flip / menu_st_n);
	menu_st_n = 0; menu_st_compose = menu_st_flip = menu_st_loop = menu_st_loop_max = menu_st_prev = 0;
}
#endif /* DIAG3DS */

/* background + window + text layer -> screen */
static void menu_compose(void)
{
	SDL_BlitSurface(text_background_0, NULL, prSDLScreen, NULL);
	if (win_set)
	{
		if (!win_geom)
		{
			int x_screen = MENU_X0 + win_x * MENU_CW;
			int y_screen = win_y * MENU_RH + 2;
			int x_corn = x_screen - 2, y_corn = y_screen - 13;
			win_ih = win_ext_bottom + 4 - y_screen;
			if (win_ih < 16) win_ih = 16;
			int w_corn = win_w * MENU_CW + 4, h_corn = win_ih + 4 + 13;
			win_dx = (prSDLScreen->w - w_corn) / 2 - x_corn;
			win_dy = (prSDLScreen->h - h_corn) / 2 - y_corn;
			if (y_corn + win_dy < 0) win_dy = -y_corn;
			win_geom = 1;
		}
		SDL_Surface *layer = text_screen;
		text_screen = prSDLScreen;
		window_draw(win_x, win_y, win_w, win_ih, win_title, win_dx, win_dy);
		text_screen = layer;
	}
	else
		win_dx = win_dy = 0;
	SDL_Rect d;
	d.x = win_dx; d.y = win_dy; d.w = 0; d.h = 0;
	SDL_BlitSurface(text_screen, NULL, prSDLScreen, &d);
}

#ifdef DIAG3DS
#define MENU_CLOCK() read_processor_time()      /* only for the menu timing statistics */
#else
#define MENU_CLOCK() 0UL
#endif

static void menu_present(unsigned long t0, unsigned long t1)   /* t0: start of compose, t1: end of compose / start of flip */
{
	SDL_Flip(prSDLScreen);
#ifdef DIAG3DS
	unsigned long t2 = MENU_CLOCK();
	/* the first pass and passes after a long wait (a modal dialog) are not counted */
	if (menu_st_prev && t2 - menu_st_prev < 1000000UL) {
		unsigned long loop = t2 - menu_st_prev;
		menu_st_n++;
		menu_st_compose += t1 - t0;
		menu_st_flip += t2 - t1;
		menu_st_loop += loop;
		if (loop > menu_st_loop_max) menu_st_loop_max = loop;
	}
	menu_st_prev = t2;
#endif
}

void text_flip_with_image(SDL_Surface *img, int x, int y)
{
	unsigned long t0 = MENU_CLOCK();
	text_force_extent(y + img->h);
	menu_compose();
	SDL_Rect dst;
	dst.x = x;
	dst.y = y + win_dy;
	dst.w = img->w;
	dst.h = img->h;
	SDL_BlitSurface(img, NULL, prSDLScreen, &dst);
	menu_present(t0, MENU_CLOCK());
}

void text_flip(void)
{
	unsigned long t0 = MENU_CLOCK();
	menu_compose();
	menu_present(t0, MENU_CLOCK());
}
#else
void text_flip_with_image(SDL_Surface *img, int x, int y)
{
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
	SDL_Delay(10);
#endif
	SDL_Rect dst;
	dst.x = 0;
	dst.y = 0;
	dst.w = MENU_ZOOM * text_screen->w;
	dst.h = MENU_ZOOM * text_screen->h;
#if MENU_ZOOM == 1
	SDL_BlitSurface(text_screen,NULL,prSDLScreen,NULL);
#else
	SDL_SoftStretch(text_screen,NULL,prSDLScreen,&dst);
#endif
	dst.x = x;
	dst.y = y;
	dst.w = img->w;
	dst.h = img->h;
	SDL_BlitSurface(img, NULL, prSDLScreen, &dst);
	SDL_Flip(prSDLScreen);
}

void text_flip(void)
{
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
	SDL_Delay(10);
#endif
#if MENU_ZOOM == 1
	SDL_BlitSurface(text_screen,NULL,prSDLScreen,NULL);
#else
	SDL_Rect dst;
	dst.x = 0;
	dst.y = 0;
	dst.w = MENU_ZOOM * text_screen->w;
	dst.h = MENU_ZOOM * text_screen->h;
	SDL_SoftStretch(text_screen,NULL,prSDLScreen,&dst);
#endif
	SDL_Flip(prSDLScreen);
}

#endif

void init_kickstart()
{
	if (uae4all_init_rom(romfile))
	{
#ifndef USE_GUICHAN
		init_text(0);
		text_draw_background();
		text_draw_window(2, 6, 42, 12, "--- ERROR ---");
		write_text(6, 12, "kickstart rom(s) not found!");
		write_text(8, 14, "Press any button to exit");
		text_flip();
		SDL_Delay(333);

		SDL_Event ev;
		while(true) {
			while (SDL_PollEvent(&ev)) {
				switch (ev.type) {
					case SDL_JOYBUTTONDOWN:
						exit(0);
				}
			}
		}
			/*
			while (SDL_PollEvent(&ev))
				SDL_Delay(10);
		while (!SDL_PollEvent(&ev))
			SDL_Delay(10);
		while (SDL_PollEvent(&ev))
			if (ev.type == SDL_QUIT)
				exit(1);
		text_draw_background();
		text_flip();
		SDL_Delay(333);
		*/
#endif
		kickstart_warning=1;
	}
	else
	{
		kickstart_warning=0;
		bReloadKickstart=1;
	}
}

void init_text(int splash)
{
#if defined(__PSP2__) || defined(__SWITCH__) || defined(__3DS__)
#ifdef __3DS__
#ifdef DIAG3DS
	log3ds_lazy(0);   /* menu: every log line synced again (the emulator is not running, so it costs nothing) */
#endif
	/* goMenu() and run_mainMenu() both call init_text(): when the menu's video mode is up already there is nothing to
	 * switch. (Every mode switch tears down and rebuilds the driver's render targets and thread: slow.) */
	if (prSDLScreen != NULL && displaying_menu && prSDLScreen->w == menu_screen_width && prSDLScreen->h == menu_screen_height) {
		video3ds_set_native(0);
	} else {
#endif
	//Display menu always in 320*240 on Vita
	if(prSDLScreen != NULL) {
#ifdef __3DS__
		/* the driver has a single texture, there is no flip chain to clear: one black frame is enough */
		for (int i=0; i<1; i++)
#else
		for (int i=0; i<10; i++)
#endif
		{
			SDL_FillRect(prSDLScreen,NULL,0);
			SDL_Flip(prSDLScreen);
		}
#ifdef __PSP2__ // NOT __SWITCH__
		private_hwdata *myhwdata=prSDLScreen->hwdata;
      vita2d_wait_rendering_done();
		vita2d_free_texture(prSDLScreen->hwdata->texture);
		SDL_free(prSDLScreen->hwdata);
		prSDLScreen->hwdata = NULL;
		prSDLScreen->pixels = NULL;
#endif
		SDL_FreeSurface(prSDLScreen);
      prSDLScreen = NULL;
	};

	displaying_menu = 1;

	prSDLScreen = SDL_SetVideoMode(menu_screen_width, menu_screen_height, 16, SDL_HWSURFACE|SDL_DOUBLEBUF);
	printf("init_text: SDL_SetVideoMode(%i, %i, 16)\n", menu_screen_width, menu_screen_height);
#ifdef DIAG3DS
	write_log("init_text: SetVideoMode(%d,%d,16) -> %p (%s), linear free %u KB\n", menu_screen_width, menu_screen_height, (void*)prSDLScreen, prSDLScreen ? "ok" : SDL_GetError(), log3ds_linear_free_kb());
#endif

#ifdef __3DS__
	video3ds_set_native(0);
#else
	float sh = 480;
	float sw = (sh * menu_screen_width) / menu_screen_height;
	int x = (960 - sw) / 2;
	int y = (544 - sh) / 2;
	SDL_SetVideoModeScaling(x, y, sw, sh);
	printf("init_text: SDL_SetVideoModeScaling(%i, %i, %i, %i)\n", x, y, (int)sw, (int)sh);
#endif

	//This requires a recent SDL-Vita branch SDL12 for example
   //https://github.com/rsn8887/SDL-Vita/tree/SDL12
   //to compile
	SDL_SetVideoModeBilinear(1);

#ifdef __PSP2__ // NOT __SWITCH__
	if(shader != NULL) {
        delete(shader);
        shader = NULL;
   }
   shader = new PSP2Shader((PSP2Shader::Shader)5);
#endif
#ifdef __3DS__
	}
#endif

#elif PANDORA
	setenv("SDL_OMAP_LAYER_SIZE","640x480",1);
	setenv("SDL_OMAP_BORDER_CUT","0,0,0,30",1);
	prSDLScreen = SDL_SetVideoMode(320, 270, 16, SDL_SWSURFACE|SDL_FULLSCREEN|SDL_DOUBLEBUF);
#else
	prSDLScreen = SDL_SetVideoMode(320, 240, 16, SDL_SWSURFACE|SDL_FULLSCREEN);
#endif


	char fname[256];

	SDL_Surface *tmp;

	if (!text_screen)
	{
#ifdef __3DS__
		text_screen=SDL_CreateRGBSurface(SDL_SWSURFACE,prSDLScreen->w/MENU_ZOOM,prSDLScreen->h/MENU_ZOOM,prSDLScreen->format->BitsPerPixel,prSDLScreen->format->Rmask,prSDLScreen->format->Gmask,prSDLScreen->format->Bmask,prSDLScreen->format->Amask);
		if (text_screen) {
			menu_layer = text_screen;
			layer_key = SDL_MapRGB(text_screen->format, 255, 0, 255);
			SDL_SetColorKey(text_screen, SDL_SRCCOLORKEY, layer_key);
			SDL_FillRect(text_screen, NULL, layer_key);
		}
		win_set = win_geom = win_popup = 0;
#else
		text_screen=SDL_CreateRGBSurface(prSDLScreen->flags,prSDLScreen->w/MENU_ZOOM,prSDLScreen->h/MENU_ZOOM,prSDLScreen->format->BitsPerPixel,prSDLScreen->format->Rmask,prSDLScreen->format->Gmask,prSDLScreen->format->Bmask,prSDLScreen->format->Amask);
#endif
		window_screen=SDL_CreateRGBSurface(prSDLScreen->flags,prSDLScreen->w/MENU_ZOOM,prSDLScreen->h/MENU_ZOOM,prSDLScreen->format->BitsPerPixel,prSDLScreen->format->Rmask,prSDLScreen->format->Gmask,prSDLScreen->format->Bmask,prSDLScreen->format->Amask);

#ifdef __3DS__
		tmp=SDL_LoadBMP(MENU_FILE_FONT8);
		if (text_screen==NULL || tmp==NULL)
			exit(-1);
		{	/* the file has white glyphs on black; the menus are black on light grey: swap the two palette entries */
			SDL_Color pal[2] = { {255, 255, 255, 0}, {0, 0, 0, 0} };
			SDL_SetColors(tmp, pal, 0, 2);
		}
		text_image_0=SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (text_image_0==NULL)
			exit(-2);
		SDL_SetColorKey(text_image_0,(SDL_SRCCOLORKEY | SDL_RLEACCEL),SDL_MapRGB(text_image_0 -> format, 255, 255, 255));
		text_image_1 = NULL;
		text_image_2 = NULL;
#else
		tmp=SDL_LoadBMP(MENU_FILE_TEXT_0);
		if (text_screen==NULL || tmp==NULL)
			exit(-1);
		text_image_0=SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (text_image_0==NULL)
			exit(-2);
#ifdef USE_SDL2
		SDL_SetColorKey(text_image_0,SDL_TRUE,SDL_MapRGB(text_image_0 -> format, 0, 0, 0));
		SDL_SetSurfaceRLE(text_image_0, 1);
#else
		SDL_SetColorKey(text_image_0,(SDL_SRCCOLORKEY | SDL_RLEACCEL),SDL_MapRGB(text_image_0 -> format, 0, 0, 0));
#endif

		tmp=SDL_LoadBMP(MENU_FILE_TEXT_1);
		if (tmp==NULL)
			text_image_1 = NULL;
		else {
			text_image_1=SDL_DisplayFormat(tmp);
			SDL_FreeSurface(tmp);
			if (text_image_1==NULL)
				exit(-2);
#ifdef USE_SDL2
			SDL_SetColorKey(text_image_1,SDL_TRUE,SDL_MapRGB(text_image_1 -> format, 0, 0, 0));
			SDL_SetSurfaceRLE(text_image_1, 1);
#else
			SDL_SetColorKey(text_image_1,(SDL_SRCCOLORKEY | SDL_RLEACCEL),SDL_MapRGB(text_image_1 -> format, 0, 0, 0));
#endif
		}

		tmp=SDL_LoadBMP(MENU_FILE_TEXT_2);
		if (tmp==NULL)
			text_image_2 = NULL;
		else {
			text_image_2=SDL_DisplayFormat(tmp);
			SDL_FreeSurface(tmp);
			if (text_image_2==NULL)
				exit(-2);
#ifdef USE_SDL2
			SDL_SetColorKey(text_image_2,SDL_TRUE,SDL_MapRGB(text_image_2 -> format, 0, 0, 0));
			SDL_SetSurfaceRLE(text_image_2, 1);
#else
			SDL_SetColorKey(text_image_2,(SDL_SRCCOLORKEY | SDL_RLEACCEL),SDL_MapRGB(text_image_2 -> format, 0, 0, 0));
#endif
		}

#endif

#ifdef __3DS__
		tmp=IMG_Load("romfs:/bg_top.png");
		if (tmp==NULL)
			exit(-3);
		text_background_0=SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (text_background_0==NULL)
			exit(-3);
		text_background_1=NULL;
#else
		tmp=SDL_LoadBMP(MENU_FILE_BACKGROUND_0);
		if (tmp==NULL)
			exit(-3);
		text_background_0=SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (text_background_0==NULL)
			exit(-3);

		tmp=SDL_LoadBMP(MENU_FILE_BACKGROUND_1);
		if (tmp==NULL)
			exit(-3);
		text_background_1=SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		if (text_background_1==NULL)
			exit(-3);
#endif

		tmp=SDL_LoadBMP(MENU_FILE_WINDOW);
		if (tmp==NULL)
			exit(-4);
		SDL_Rect dest;
		dest.w=32;
		dest.h=24;
		for (int y=0;y<10;y++)
		{
			//text_window_background
			dest.y=24*y;
			for(int x=0;x<15;x++)
			{
				dest.x=32*x;
				SDL_BlitSurface(tmp,NULL,window_screen,&dest);
			}
		}
		SDL_FreeSurface(tmp);
	}
	if (splash)
	{
		SDL_Surface *sur;
		SDL_Rect r;
		int i,j;

		obten_colores();
#if !defined(__SWITCH__) && !defined(__PSP2__) && !defined(__3DS__)
		if (skipintro)
#endif
			goto skipintro;
		tmp=SDL_LoadBMP(MENU_FILE_SPLASH);
		if (tmp==NULL)
			exit(-6);
		sur = SDL_DisplayFormat(tmp);
		SDL_FreeSurface(tmp);
		r.x=(text_screen->w - sur->w)/2;
		r.y=(text_screen->h - sur->h)/2;
		r.h=sur->w;
		r.w=sur->h;
		SDL_FillRect(text_screen,NULL,0xFFFFFFFF);
		for (i=128;i>-8;i-=8)
		{
			SDL_Delay(50);
			SDL_FillRect(text_screen,NULL,0xFFFFFFFF);
			SDL_BlitSurface(sur,NULL,text_screen,&r);
			fade16(text_screen,i);
			text_flip();
		}
		SDL_Delay(3000);
		for(i=0;i<128;i+=16)
		{
			SDL_Delay(50);
			SDL_FillRect(text_screen,NULL,0xFFFFFFFF);
			SDL_BlitSurface(sur,NULL,text_screen,&r);
			fade16(text_screen,i);
			text_flip();
		}
		for(i=128;i>-8;i-=8)
		{
			SDL_Delay(50);
			text_draw_background();
			fade16(text_screen,i);
			text_flip();
		}
		SDL_FreeSurface(sur);
	}
	else
	{
#if !defined(__PSP2__) && !defined(__SWITCH__) && !defined(__3DS__)
		SDL_FillRect(text_screen,NULL,0xFFFFFFFF);
#endif
		text_flip();
		uae4all_resume_music();
	}
skipintro:
	menu_msg_time=SDL_GetTicks();
}

void quit_text(void)
{
	SDL_FreeSurface(text_image_0);
	if (text_image_1)
		SDL_FreeSurface(text_image_1);
	if (text_image_2)
		SDL_FreeSurface(text_image_2);
	text_image_0 = NULL;
	text_image_1 = NULL;
	text_image_2 = NULL;
	SDL_FreeSurface(text_background_0);
	if (text_background_1) SDL_FreeSurface(text_background_1);
	text_background_0 = NULL;
	text_background_1 = NULL;
	SDL_FreeSurface(text_window_background);
	text_window_background = NULL;
	SDL_FreeSurface(text_screen);
	text_screen = NULL;
	SDL_FreeSurface(window_screen);
	window_screen = NULL;
}

#ifdef __3DS__
void text_force_extent(int bottom)
{
	if (!win_popup && bottom > win_ext_bottom)
		win_ext_bottom = bottom;
}
#endif

#ifdef __3DS__
/* Text that would run over the right edge of the window it is written into (long file names) is cut off one column before the frame. */
static const char *fit_text(int x, const char *str, char *buf, size_t size)
{
	if (fit_x1 <= fit_x0 || x < fit_x0 || x >= fit_x1)
		return str;
	int max = fit_x1 - x - 1;
	if (max < 0) max = 0;
	if ((size_t)max >= size) max = (int)size - 1;
	if (strlen(str) <= (size_t)max)
		return str;
	memcpy(buf, str, max);
	buf[max] = 0;
	return buf;
}
#endif

void write_text(int x, int y, const char * str)
{
#ifdef __3DS__
	char fit[128];
	str = fit_text(x, str, fit, sizeof(fit));
	text_force_extent(y * MENU_RH + 8);
#endif
	write_text_pos(MENU_X0 + x * MENU_CW, y * MENU_RH, str);
}

#ifdef __3DS__
void write_text_pos(int x, int y, const char * str)
{
	SDL_Rect src, dest;
	src.w = 8;
	src.h = 8;
	for (int i = 0; str[i] != 0 && i <= 60; i++)
	{
		int c = (str[i] & 0x7f) - 32;
		if (c <= 0)
			continue;                          // blank
		src.x = (c & 15) * 8;
		src.y = (c >> 4) * 8;
		dest.x = x + i * MENU_CW;
		dest.y = y;
		SDL_BlitSurface(text_image_0, &src, text_screen, &dest);
	}
}
#else
void write_text_pos(int x, int y, const char * str)
{
	int i, c;
	SDL_Rect src, dest;
	SDL_Surface *text_image;

	for (i = 0; i < strlen(str); i++)
    {
      c = -1;


      if (str[i] >= '0' && str[i] <= '9')
		c = str[i] - '0';
      else if (str[i] >= 'A' && str[i] <= 'Z')
		c = str[i] - 'A' + 10;
      else if (str[i] >= 'a' && str[i] <= 'z')
		c = str[i] - 'a' + 36;
      else if (str[i] == '#')
		c = 62;
      else if (str[i] == '=')
		c = 63;
      else if (str[i] == '.')
		c = 64;
      else if (str[i] == '_')
		c = -2;
      else if (str[i] == '-')
		c = -3;
      else if (str[i] == '(')
		c = 65;
      else if (str[i] == ')')
		c = 66;

		if (c >= 0)
		{
		  src.x = c * 7;
		  src.y = 0;
		  src.w = 7;
		  src.h = 8;

		  dest.x = x + i * 7;
		  dest.y = y; //10;
		  dest.w = 7;
		  dest.h = 8;
		  switch (mainMenu_font) {
			  case 0:
			  	text_image = text_image_0;
				break;
			  case 1:
			  	text_image = text_image_1;
				break;
			  case 2:
			  	text_image = text_image_2;
				break;
			  default:
			  	text_image = text_image_0;
		  }
		  if (text_image == NULL) {
			  text_image = text_image_0;
		  }
		  SDL_BlitSurface(text_image, &src,
				  text_screen, &dest);
		}
		else if (c == -2 || c == -3)
		{
		  dest.x = x + i * 7;

		  if (c == -2)
			dest.y = y /*10*/ + 7;
		  else if (c == -3)
			dest.y = y /*10*/ + 3;
		  dest.w = 7;
		  dest.h = 1;

		  SDL_FillRect(text_screen, &dest, menu_barra0_color);
		}
		if (i>60)
			break;
    }
}
#endif

void write_text_inv(int x, int y, const char * str)
{
  SDL_Rect dest;
#ifdef __3DS__
  char fit[128];
  str = fit_text(x, str, fit, sizeof(fit));          /* before the bar is sized */
#endif
  dest.x = MENU_X0 + (x * MENU_CW) -2 ;
#ifdef __3DS__
  dest.y = (y * MENU_RH) - 1;                        /* two-row menu items: bars of neighbouring items keep a 2 px gap */
  dest.h = 2 * MENU_RH - 2;
#else
  dest.y = (y * 7) /*10*/ - 2;
  dest.h = 12;
#endif
  dest.w = (strlen(str) * MENU_CW) + 4;

  SDL_FillRect(text_screen, &dest, menu_inv_color);
#ifdef __3DS__
  text_force_extent(dest.y + dest.h);
#endif

  write_text(x, y, str);
}

void write_centered_text(int y, char * str)
{
  write_text(40 - (strlen(str) / 2), y/2, str);
}

void write_num(int x, int y, int v)
{
  char str[24];

  snprintf(str, 24, "%d", v);
  write_text(x, y, str);
}

void write_num_inv(int x, int y, int v)
{
  SDL_Rect dest;
  int i,l=1;

  for(i=10;i<1000000;i*=10)
	if (v/i)
		l++;
  	else
		break;

  dest.x = MENU_X0 + (x * MENU_CW) -2 ;
#ifdef __3DS__
  dest.y = (y * MENU_RH) - 1;
  dest.h = 2 * MENU_RH - 2;
#else
  dest.y = (y * 7) /*10*/ - 2;
  dest.h = 12;
#endif
  dest.w = (l * MENU_CW) + 4;

  SDL_FillRect(text_screen, &dest, menu_inv_color);

  write_num(x, y, v);
}

/* h (interior height) is in pixels; dx/dy shift the whole window (3DS: centering) */
static void window_draw(int x, int y, int w, int ih, const char *title, int dx, int dy)
{
	int offset_x = MENU_X0;
	int x_screen = offset_x + x * MENU_CW + dx;
	int y_screen = y * MENU_RH + 2 + dy;

	int x_corn = x_screen-2;
	int y_corn = y_screen-13;
	int w_corn = (w*MENU_CW)+4;
	int h_corn = ih+4+13;

	int x_shadow = x_corn+w_corn;
	int y_shadow = y_corn+6;
	int w_shadow = 10;
	int h_shadow = h_corn+4;

	int x_shadow_d = x_corn+5;
	int y_shadow_d = y_corn+h_corn;
	int w_shadow_d = w_corn-5;
	int h_shadow_d = 10;

	SDL_Rect dest;

	dest.x = x_shadow;
	dest.y = y_shadow;
	dest.w = w_shadow;
	dest.h = h_shadow;

	SDL_FillRect(text_screen, &dest, menu_win0_color);

	dest.x = x_shadow_d;
	dest.y = y_shadow_d;
	dest.w = w_shadow_d;
	dest.h = h_shadow_d;

	SDL_FillRect(text_screen, &dest, menu_win0_color);

	dest.x = x_corn;
	dest.y = y_corn;
	dest.w = w_corn;
	dest.h = h_corn;

	SDL_FillRect(text_screen, &dest, menu_win1_color);

	dest.x=x_screen;
	dest.y=y_screen;
	dest.w=w*MENU_CW;
	dest.h=ih;
#ifdef __3DS__
	SDL_Rect src;                                 // the window pattern is a uniform tile: any part of it will do
	src.x = 0; src.y = 0; src.w = dest.w; src.h = dest.h;
	SDL_BlitSurface(window_screen,&src,text_screen,&dest);
#else
	SDL_BlitSurface(window_screen,&dest,text_screen,&dest);
#endif

	write_text_pos(offset_x + dx + (x + ((w - (int)strlen(title)) / 2)) * MENU_CW, y_screen - 10, title);   /* 3 px below the top of the frame */
}

void text_draw_window(int x, int y, int w, int h, const char *title)
{
#ifdef __3DS__
	if (text_screen != NULL && text_screen == menu_layer)
	{
		fit_x0 = x; fit_x1 = x + w;     /* text that follows is written into this window */
		if (!win_set)
		{
			/* the main window of this screen: drawn by text_flip() once the amount of text is known */
			win_set = 1;
			win_geom = 0;
			win_popup = 0;
			win_x = x; win_y = y; win_w = w;
			strncpy(win_title, title, sizeof(win_title) - 1);
			win_title[sizeof(win_title) - 1] = 0;
			return;
		}
		win_popup = 1;      // message box on top of the menu: drawn into the layer, the size of the main window stays
	}
#endif
	window_draw(x, y, w, (h * 8 * MENU_RH) / 7, title, 0, 0);   /* h counts 8 px units of the original 7 px rows */
}

void _text_draw_window(SDL_Surface *sf, int x, int y, int w, int h, const char *title)
{
	SDL_Surface *back=text_screen;
	text_screen=sf;
	text_draw_window(x,y,w,h,title);
	text_screen=back;
}

void text_draw_barra(int x, int y, int w, int h, int per, int max)
{
	SDL_Rect dest;
	if (h>5)
		h-=4;
	dest.x=x-1;
	dest.y=y-1;
	dest.w=w+2;
	dest.h=h+2;
	SDL_FillRect(text_screen, &dest, menu_barra1_color);
	if (per>max)
		per=max;
	dest.x=x;
	dest.y=y;
	dest.h=h;
	dest.w=(w*per)/max;
	SDL_FillRect(text_screen, &dest, menu_barra0_color);
#ifdef __3DS__
	text_force_extent(dest.y + dest.h + 1);
#endif
}

void text_draw_window_bar(int x, int y, int w, int h, int per, int max, const char *title)
{
	text_draw_window(x,y,w,h,title);
	text_draw_barra(x+4, y+28, w-24, 12, per, max);
	write_text((x/8)+4,(y/8)+1,"Please wait");
}

void _text_draw_window_bar(SDL_Surface *sf, int x, int y, int w, int h, int per, int max, const char *title)
{
	SDL_Surface *back=text_screen;
	text_screen=sf;
	text_draw_window_bar(x,y,w,h,per,max,title);
	text_screen=back;
}
