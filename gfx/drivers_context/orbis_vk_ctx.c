/*  RetroArch - A frontend for libretro.
 *  Copyright (C) 2016-2017 - Hans-Kristian Arntzen
 *
 *  RetroArch is free software: you can redistribute it and/or modify it under the terms
 *  of the GNU General Public License as published by the Free Software Found-
 *  ation, either version 3 of the License, or (at your option) any later version.
 *
 *  RetroArch is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 *  without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR
 *  PURPOSE.  See the GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License along with RetroArch.
 *  If not, see <http://www.gnu.org/licenses/>.
 */

#include <compat/strl.h>
#include <string/stdstring.h>
#include <retro_timers.h>

#ifdef HAVE_CONFIG_H
#include "../../config.h"
#endif

#include "../common/vulkan_common.h"
#include "../../verbosity.h"
#include "../common/orbis_vulkan.h"

typedef struct
{
   gfx_ctx_vulkan_data_t vk;
   int swap_interval;
   unsigned width;
   unsigned height;
} orbis_vk_ctx_data_t;

static void gfx_ctx_vk_orbis_destroy(void *data)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;
   if (!ctx)
      return;

   vulkan_context_destroy(&ctx->vk, true);
#ifdef HAVE_THREADS
   if (ctx->vk.context.queue_lock)
      slock_free(ctx->vk.context.queue_lock);
#endif
   free(ctx);
}

static void gfx_ctx_vk_orbis_get_video_size(void *data,
      unsigned *width, unsigned *height)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;
   *width                      = ctx->width;
   *height                     = ctx->height;
}

static float gfx_ctx_vk_orbis_get_refresh_rate(void *data)
{
   return 60.0f / 1.001f;
}


static void *gfx_ctx_vk_orbis_init(void *video_driver)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)
      calloc(1, sizeof(*ctx));
   if (!ctx)
       return NULL;

   if (!vulkan_context_init(&ctx->vk, VULKAN_WSI_ORBIS))
   {
      RARCH_ERR("[Vulkan] Failed to create Vulkan context.\n");
      goto error;
   }

   return ctx;

error:
   gfx_ctx_vk_orbis_destroy(ctx);
   return NULL;
}

static void gfx_ctx_vk_orbis_check_window(void *data, bool *quit,
      bool *resize, unsigned *width, unsigned *height)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;
   *resize                     = (ctx->vk.flags & VK_DATA_FLAG_NEED_NEW_SWAPCHAIN) ? true : false;

   if (ctx->width != *width || ctx->height != *height)
   {
      *width                   = ctx->width;
      *height                  = ctx->height;
      *resize                  = true;
   }

   *quit                       = false;
}

static bool gfx_ctx_vk_orbis_set_resize(void *data,
      unsigned width, unsigned height)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;

   ctx->width                  = width;
   ctx->height                 = height;

   if (!vulkan_create_swapchain(&ctx->vk, ctx->width, ctx->height,
            ctx->swap_interval))
   {
      RARCH_ERR("[Vulkan] Failed to update swapchain.\n");
      return false;
   }

   if (ctx->vk.flags & VK_DATA_FLAG_CREATED_NEW_SWAPCHAIN)
      vulkan_acquire_next_image(&ctx->vk);

   ctx->vk.context.flags      |=  VK_CTX_FLAG_INVALID_SWAPCHAIN;
   ctx->vk.flags              &= ~VK_DATA_FLAG_NEED_NEW_SWAPCHAIN;
   return true;
}

static bool gfx_ctx_vk_orbis_set_video_mode(void *data,
      unsigned width, unsigned height,
      bool fullscreen)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;

   if (!vulkan_surface_create(&ctx->vk, VULKAN_WSI_ORBIS, NULL, NULL,
            ORBIS_VK_WIDTH, ORBIS_VK_HEIGHT, ctx->swap_interval))
   {
      RARCH_ERR("[Vulkan] Failed to create surface.\n");
      return false;
   }

   ctx->width               = ctx->vk.context.swapchain_width;
   ctx->height              = ctx->vk.context.swapchain_height;
   return true;
}

static void gfx_ctx_vk_orbis_input_driver(void *data,
      const char *joypad_name,
      input_driver_t **input, void **input_data)
{
   *input      = NULL;
   *input_data = NULL;
}

static enum gfx_ctx_api gfx_ctx_vk_orbis_get_api(void *data)
{
   return GFX_CTX_VULKAN_API;
}

static bool gfx_ctx_vk_orbis_bind_api(void *data,
      enum gfx_ctx_api api, unsigned major, unsigned minor)
{
   return (api == GFX_CTX_VULKAN_API);
}

static void gfx_ctx_vk_orbis_set_flags(void *data, uint32_t flags) { }
static bool gfx_ctx_vk_orbis_has_focus(void *data) { return true; }
static bool gfx_ctx_vk_orbis_suppress_screensaver(void *data, bool enable) { return false; }
static gfx_ctx_proc_t gfx_ctx_vk_orbis_get_proc_address(const char *symbol) { return NULL; }

static void gfx_ctx_vk_orbis_set_swap_interval(void *data,
      int swap_interval)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;

   if (ctx->swap_interval != swap_interval)
   {
      ctx->swap_interval = swap_interval;
      if (ctx->vk.swapchain)
         ctx->vk.flags  |= VK_DATA_FLAG_NEED_NEW_SWAPCHAIN;
   }
}

static void gfx_ctx_vk_orbis_swap_buffers(void *data)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;
   if (ctx->vk.context.flags & VK_CTX_FLAG_HAS_ACQUIRED_SWAPCHAIN)
   {
      ctx->vk.context.flags &= ~VK_CTX_FLAG_HAS_ACQUIRED_SWAPCHAIN;
      if (ctx->vk.swapchain == VK_NULL_HANDLE)
      {
         retro_sleep(10);
      }
      else
         vulkan_present(&ctx->vk, ctx->vk.context.current_swapchain_index);
   }
   vulkan_acquire_next_image(&ctx->vk);
}

static uint32_t gfx_ctx_vk_orbis_get_flags(void *data)
{
   uint32_t flags = 0;

#if defined(HAVE_SLANG) && defined(HAVE_SPIRV_CROSS)
   BIT32_SET(flags, GFX_CTX_FLAGS_SHADERS_SLANG);
#endif

   return flags;
}

static void *gfx_ctx_vk_orbis_get_context_data(void *data)
{
   orbis_vk_ctx_data_t *ctx = (orbis_vk_ctx_data_t*)data;
   return &ctx->vk.context;
}

const gfx_ctx_driver_t gfx_ctx_vk_orbis = {
   gfx_ctx_vk_orbis_init,
   gfx_ctx_vk_orbis_destroy,
   gfx_ctx_vk_orbis_get_api,
   gfx_ctx_vk_orbis_bind_api,
   gfx_ctx_vk_orbis_set_swap_interval,
   gfx_ctx_vk_orbis_set_video_mode,
   gfx_ctx_vk_orbis_get_video_size,
   gfx_ctx_vk_orbis_get_refresh_rate,
   NULL,                                        /* get_video_output_size */
   NULL,                                        /* get_video_output_prev */
   NULL,                                        /* get_video_output_next */
   NULL,                                        /* get_metrics */
   NULL,
   NULL,                                        /* update_title */
   gfx_ctx_vk_orbis_check_window,
   gfx_ctx_vk_orbis_set_resize,
   gfx_ctx_vk_orbis_has_focus,
   gfx_ctx_vk_orbis_suppress_screensaver,
   false,                                       /* has_windowed */
   gfx_ctx_vk_orbis_swap_buffers,
   gfx_ctx_vk_orbis_input_driver,
   gfx_ctx_vk_orbis_get_proc_address,
   NULL,
   NULL,
   NULL,
   "vk_orbis",
   gfx_ctx_vk_orbis_get_flags,
   gfx_ctx_vk_orbis_set_flags,
   NULL,
   gfx_ctx_vk_orbis_get_context_data,
   NULL                                         /* make_current */
};
