/*
 * Lumen — unofficial Stream.place viewer for the Wii U.
 *
 * ProcUI is owned by SDL2's Wii U video driver. Lumen never calls
 * ProcUIInit/ProcUIProcessMessages; foreground transitions arrive as SDL_APP_*
 * events below. WUT owns nn::ac, so there is no network init here either.
 */

#include "app/app.h"
#include "api/client.h"
#include "input/controllers.h"
#include "input/input.h"
#include "storage/settings.h"
#include "ui/render.h"
#include "util/buildinfo.h"
#include "util/cpu_thread.h"
#include "util/log.h"
#include "util/paths.h"
#include "util/rng.h"

#include <SDL.h>
#include <SDL_image.h>
#include <SDL_ttf.h>

#include <stdio.h>
#include <stdlib.h>

#define FONT_FILE "font.ttf"
#define CA_FILE "cacert.pem"
#define ENTROPY_FILE "entropy.bin"
#define ENTROPY_STATE_FILE "entropy.state"
#define FRAME_DELAY_MS 16

typedef struct {
   bool sdl_up;
   bool ttf_up;
   bool img_up;
   bool api_up;
   bool foreground;
   bool running;
   lumen_render *tv;
   lumen_render *drc;
   lumen_api api;
   lumen_input input;
   lumen_app *app;
} lumen_context;

static void
shutdown_all(lumen_context *ctx)
{
   if (ctx->app) {
      lumen_app_destroy(ctx->app);
      ctx->app = NULL;
   }
   if (ctx->api_up) {
      lumen_api_shutdown(&ctx->api);
      ctx->api_up = false;
   }
   if (ctx->drc) {
      lumen_render_destroy(ctx->drc);
      ctx->drc = NULL;
   }
   if (ctx->tv) {
      lumen_render_destroy(ctx->tv);
      ctx->tv = NULL;
   }
   if (ctx->img_up) {
      IMG_Quit();
      ctx->img_up = false;
   }
   if (ctx->ttf_up) {
      TTF_Quit();
      ctx->ttf_up = false;
   }
   if (ctx->sdl_up) {
      lumen_controllers_close_all();
      SDL_Quit();
      ctx->sdl_up = false;
   }
   lumen_rng_shutdown();
   LUMEN_LOGI("lumen shutting down");
   lumen_log_shutdown();
   lumen_paths_shutdown();
}

static bool
startup(lumen_context *ctx)
{
   bool have_content = lumen_paths_init();
   lumen_log_init();
   LUMEN_LOGI("lumen %s (%s) build %u", lumen_build_describe(), lumen_build_date(),
              lumen_build_number());
   lumen_paths_log();
   lumen_cpu_thread_log_placement("main");
   if (!have_content) {
      LUMEN_LOGE("bundled content not found — check that the WUHB included romfs/");
   }

   char entropy_path[LUMEN_PATH_MAX];
   char state_path[LUMEN_PATH_MAX];
   if (!lumen_data_path(entropy_path, sizeof(entropy_path), ENTROPY_FILE) ||
       !lumen_data_path(state_path, sizeof(state_path), ENTROPY_STATE_FILE) ||
       !lumen_rng_init(entropy_path, state_path)) {
      LUMEN_LOGE("no usable entropy seed: refusing to enable HTTPS");
      return false;
   }

   if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER |
                SDL_INIT_TIMER) < 0) {
      LUMEN_LOGE("SDL_Init failed: %s", SDL_GetError());
      return false;
   }
   ctx->sdl_up = true;
   lumen_controllers_open_connected();

   if (TTF_Init() < 0) {
      LUMEN_LOGE("TTF_Init failed: %s", TTF_GetError());
      return false;
   }
   ctx->ttf_up = true;

   const int img_flags = IMG_INIT_JPG | IMG_INIT_PNG;
   if ((IMG_Init(img_flags) & img_flags) != img_flags) {
      LUMEN_LOGW("SDL_image failed: %s", SDL_GetError());
      /* IMG_Init can partially succeed; ctx->img_up stays false, so release
       * those flags here rather than leaving them initialised at shutdown. */
      IMG_Quit();
   } else {
      ctx->img_up = true;
   }

   char font_path[LUMEN_PATH_MAX];
   if (!lumen_content_path(font_path, sizeof(font_path), FONT_FILE)) {
      LUMEN_LOGE("could not resolve bundled font");
      snprintf(font_path, sizeof(font_path), "%s", FONT_FILE);
   }

   lumen_settings settings;
   char settings_path[LUMEN_PATH_MAX];
   if (!lumen_data_path(settings_path, sizeof(settings_path), "lumen-settings.conf")) {
      snprintf(settings_path, sizeof(settings_path), "lumen-settings.conf");
   }
   lumen_settings_load(settings_path, &settings);

   ctx->tv = lumen_render_create(LUMEN_SURFACE_TV, font_path, true, settings.text_scale);
   if (!ctx->tv) return false;
   ctx->drc = lumen_render_create(LUMEN_SURFACE_DRC, font_path, false,
                                  settings.text_scale);
   if (!ctx->drc) return false;

   char ca_path[LUMEN_PATH_MAX];
   if (!lumen_content_path(ca_path, sizeof(ca_path), CA_FILE)) {
      LUMEN_LOGE("could not resolve bundled CA bundle; HTTPS will fail verification");
      snprintf(ca_path, sizeof(ca_path), "%s", CA_FILE);
   }

   wf_status status = lumen_api_init(&ctx->api, settings.api_base, ca_path,
                                     settings.timeout_ms);
   if (status != WF_OK) {
      LUMEN_LOGE("API client failed to start (%d)", (int) status);
      return false;
   }
   ctx->api_up = true;

   lumen_input_init(&ctx->input);
   ctx->app = lumen_app_create(ctx->tv, ctx->drc, &ctx->api, settings_path);
   if (!ctx->app) return false;

   ctx->foreground = true;
   ctx->running = true;
   return true;
}

static void
pump_events(lumen_context *ctx)
{
   SDL_Event event;
   while (SDL_PollEvent(&event)) {
      if (lumen_controllers_handle_event(&event)) {
         LUMEN_LOGI("controller removed — clearing held input");
         lumen_input_reset(&ctx->input);
      }
      switch (event.type) {
         case SDL_QUIT:
            LUMEN_LOGI("SDL_QUIT received — returning to the Wii U Menu");
            ctx->running = false;
            break;
         case SDL_APP_WILLENTERBACKGROUND:
            LUMEN_LOGI("entering background");
            lumen_input_reset(&ctx->input);
            ctx->foreground = false;
            break;
         case SDL_APP_DIDENTERFOREGROUND:
            LUMEN_LOGI("returned to foreground");
            lumen_input_reset(&ctx->input);
            ctx->foreground = true;
            if (ctx->app) lumen_app_flush_textures(ctx->app);
            break;
         case SDL_APP_TERMINATING:
            LUMEN_LOGI("SDL_APP_TERMINATING received");
            ctx->running = false;
            break;
         default:
            lumen_input_handle_event(&ctx->input, &event);
            break;
      }
   }
}

int
main(int argc, char **argv)
{
   (void) argc;
   (void) argv;

   lumen_context ctx;
   SDL_memset(&ctx, 0, sizeof(ctx));
   if (!startup(&ctx)) {
      shutdown_all(&ctx);
      return EXIT_FAILURE;
   }

   LUMEN_LOGI("lumen running");
   while (ctx.running) {
      uint32_t now = SDL_GetTicks();
      lumen_input_begin_frame(&ctx.input, now);
      pump_events(&ctx);
      lumen_input_end_frame(&ctx.input, now);
      if (!ctx.running) break;

      if (!ctx.foreground) {
         SDL_Delay(FRAME_DELAY_MS);
         continue;
      }

      lumen_app_update(ctx.app, &ctx.input, now);
      if (lumen_app_should_quit(ctx.app)) break;

      lumen_app_pump_images(ctx.app);

      /* TV first with PREVENT_SWAP, GamePad second swaps both scan buffers. */
      lumen_render_begin(ctx.tv);
      lumen_app_draw(ctx.app, ctx.tv, LUMEN_SURFACE_TV);
      lumen_render_end(ctx.tv);

      lumen_render_begin(ctx.drc);
      lumen_app_draw(ctx.app, ctx.drc, LUMEN_SURFACE_DRC);
      lumen_render_end(ctx.drc);
   }

   shutdown_all(&ctx);
   return EXIT_SUCCESS;
}
