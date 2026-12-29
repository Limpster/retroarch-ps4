/*  RetroArch - A frontend for libretro.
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

/* Vulkan on the PS4: Mesa's RADV is linked into the executable (see
 * ps4-build/mesa.sh). It has no window system there, so this file sits
 * between RADV and its users (RetroArch and the core) and adds
 * VK_KHR_surface and VK_KHR_swapchain on top of VideoOut:
 *
 * - The swapchain is three linear 1080p images that are registered as
 *   VideoOut buffers. They live as long as the device; a "new" swapchain
 *   gets the same images again.
 * - Presenting queues a flip behind the work the GPU was given before, so
 *   the CPU does not wait for the frame. Acquiring waits until an image is
 *   neither shown nor queued, which paces RetroArch to the display.
 * - Queue calls are serialised here, because acquiring submits as well.
 * - The PS4 port of RADV fails on a submission that waits for semaphores
 *   without any command buffer; an empty command buffer is added to it. */

#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include "orbis_vulkan.h"
#include "../../verbosity.h"

#define ORBIS_VK_IMAGES       3
#define ORBIS_VK_FORMAT       VK_FORMAT_R8G8B8A8_UNORM
#define ORBIS_VK_FB_ALIGN     (2u << 20) /* VideoOut buffers */
#define ORBIS_VK_MAX_QUEUES   8
#define ORBIS_VK_MAX_SUBMITS  16

/* RADV */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(
      VkInstance instance, const char *name);
/* Its PS4 winsys: flip once the GPU has finished what it was given. */
int ac_ps4_submit_flip(int video, unsigned buffer, unsigned mode, int64_t arg);

#define ORBIS_VK_DEVICE_FUNCS(X) \
   X(vkDestroyDevice) X(vkGetDeviceQueue) X(vkGetDeviceQueue2) \
   X(vkDeviceWaitIdle) X(vkQueueWaitIdle) X(vkQueueSubmit) \
   X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) \
   X(vkGetImageSubresourceLayout) X(vkBindImageMemory) \
   X(vkAllocateMemory) X(vkFreeMemory) X(vkMapMemory) \
   X(vkCreateCommandPool) X(vkDestroyCommandPool) \
   X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer)

typedef struct
{
   VkQueue queue;
   uint32_t family;
   VkCommandPool pool;
   VkCommandBuffer empty; /* for submissions that only wait */
} orbis_vk_queue_t;

static struct
{
   VkInstance instance;
   VkPhysicalDevice gpu;
   VkDevice device;
#define X(name) PFN_##name name;
   ORBIS_VK_DEVICE_FUNCS(X)
#undef X
   PFN_vkGetDeviceProcAddr vkGetDeviceProcAddr;
   orbis_vk_queue_t queues[ORBIS_VK_MAX_QUEUES];
   unsigned num_queues;

   int video;             /* VideoOut handle, 0 when closed */
   int buffer_set;
   bool ready;            /* images exist and are registered */
   OrbisKernelEqueue flip_queue;
   VkImage images[ORBIS_VK_IMAGES];
   VkDeviceMemory memory[ORBIS_VK_IMAGES];
   int64_t last_flip[ORBIS_VK_IMAGES]; /* number of its last flip, 0: none */
   bool acquired[ORBIS_VK_IMAGES];
   int64_t flips;         /* flips queued so far */
   unsigned next;
   VkPresentModeKHR mode;
} st;

/* Recursive use does not happen: only the real functions run under them. */
static pthread_mutex_t queue_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t flip_lock  = PTHREAD_MUTEX_INITIALIZER;

/* Any distinct non-null values do. */
static int surface_tag, swapchain_tag;
#define ORBIS_VK_SURFACE   ((VkSurfaceKHR)(uintptr_t)&surface_tag)
#define ORBIS_VK_SWAPCHAIN ((VkSwapchainKHR)(uintptr_t)&swapchain_tag)

/* Queues */

static orbis_vk_queue_t *orbis_vk_find_queue(VkQueue queue)
{
   unsigned i;
   for (i = 0; i < st.num_queues; i++)
      if (st.queues[i].queue == queue)
         return &st.queues[i];
   return NULL;
}

static void orbis_vk_note_queue(VkQueue queue, uint32_t family)
{
   pthread_mutex_lock(&queue_lock);
   if (     queue != VK_NULL_HANDLE
         && !orbis_vk_find_queue(queue)
         && st.num_queues < ORBIS_VK_MAX_QUEUES)
   {
      orbis_vk_queue_t *q = &st.queues[st.num_queues++];
      memset(q, 0, sizeof(*q));
      q->queue  = queue;
      q->family = family;
   }
   pthread_mutex_unlock(&queue_lock);
}

/* With queue_lock held. */
static VkCommandBuffer orbis_vk_empty_commands(VkQueue queue)
{
   VkCommandPoolCreateInfo pool_info  = {
      VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
   VkCommandBufferAllocateInfo info   = {
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
   VkCommandBufferBeginInfo begin     = {
      VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
   VkCommandBuffer cmd                = VK_NULL_HANDLE;
   orbis_vk_queue_t *q                = orbis_vk_find_queue(queue);

   if (!q)
      return VK_NULL_HANDLE;
   if (q->empty != VK_NULL_HANDLE)
      return q->empty;

   pool_info.queueFamilyIndex = q->family;
   if (     q->pool == VK_NULL_HANDLE
         && st.vkCreateCommandPool(st.device, &pool_info, NULL, &q->pool)
            != VK_SUCCESS)
      return VK_NULL_HANDLE;

   info.commandPool        = q->pool;
   info.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
   info.commandBufferCount = 1;
   begin.flags             = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT;
   if (     st.vkAllocateCommandBuffers(st.device, &info, &cmd) != VK_SUCCESS
         || st.vkBeginCommandBuffer(cmd, &begin)                != VK_SUCCESS
         || st.vkEndCommandBuffer(cmd)                          != VK_SUCCESS)
      return VK_NULL_HANDLE;
   q->empty = cmd;
   return cmd;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkQueueSubmit(VkQueue queue,
      uint32_t count, const VkSubmitInfo *submits, VkFence fence)
{
   uint32_t i;
   VkSubmitInfo local[ORBIS_VK_MAX_SUBMITS];
   VkSubmitInfo *copy    = local;
   VkResult res;
   VkCommandBuffer empty = VK_NULL_HANDLE;

   pthread_mutex_lock(&queue_lock);
   for (i = 0; i < count; i++)
      if (submits[i].waitSemaphoreCount && !submits[i].commandBufferCount)
         break;
   if (i < count && (empty = orbis_vk_empty_commands(queue)))
   {
      if (count > ORBIS_VK_MAX_SUBMITS)
         copy = (VkSubmitInfo*)malloc(count * sizeof(*copy));
      if (copy)
      {
         memcpy(copy, submits, count * sizeof(*copy));
         for (i = 0; i < count; i++)
         {
            /* A chained structure may describe the command buffers one by
             * one; the only one used here with them is for timelines. */
            if (copy[i].waitSemaphoreCount && !copy[i].commandBufferCount)
            {
               copy[i].commandBufferCount = 1;
               copy[i].pCommandBuffers    = &empty;
            }
         }
         submits = copy;
      }
   }
   res = st.vkQueueSubmit(queue, count, submits, fence);
   pthread_mutex_unlock(&queue_lock);
   if (copy != local)
      free(copy);
   return res;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkQueueWaitIdle(VkQueue queue)
{
   VkResult res;
   pthread_mutex_lock(&queue_lock);
   res = st.vkQueueWaitIdle(queue);
   pthread_mutex_unlock(&queue_lock);
   return res;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkDeviceWaitIdle(VkDevice device)
{
   VkResult res;
   pthread_mutex_lock(&queue_lock);
   res = st.vkDeviceWaitIdle(device);
   pthread_mutex_unlock(&queue_lock);
   return res;
}

static VKAPI_ATTR void VKAPI_CALL orbis_vkGetDeviceQueue(VkDevice device,
      uint32_t family, uint32_t index, VkQueue *queue)
{
   st.vkGetDeviceQueue(device, family, index, queue);
   orbis_vk_note_queue(*queue, family);
}

static VKAPI_ATTR void VKAPI_CALL orbis_vkGetDeviceQueue2(VkDevice device,
      const VkDeviceQueueInfo2 *info, VkQueue *queue)
{
   st.vkGetDeviceQueue2(device, info, queue);
   orbis_vk_note_queue(*queue, info->queueFamilyIndex);
}

/* VideoOut */

/* Number of the flip that is on the screen. With flip_lock held. */
static int64_t orbis_vk_shown(void)
{
   OrbisVideoOutFlipStatus status;
   memset(&status, 0, sizeof(status));
   if (sceVideoOutGetFlipStatus(st.video, &status) < 0)
      return st.flips; /* do not hang on a broken display */
   /* Before the first flip the argument is not one of ours. */
   if (status.flipArg < 0 || status.flipArg > st.flips)
      return 0;
   return status.flipArg;
}

static void orbis_vk_wait_flip(unsigned usec)
{
   OrbisKernelEvent ev;
   int count              = 0;
   OrbisKernelUseconds us = usec;
   sceKernelWaitEqueue(st.flip_queue, &ev, 1, &count, &us);
}

static void orbis_vk_close_video(void)
{
   unsigned i;

   pthread_mutex_lock(&flip_lock);
   if (st.video > 0)
   {
      /* Let the queued flips happen (at most half a second). */
      for (i = 0; i < 30 && orbis_vk_shown() < st.flips; i++)
         orbis_vk_wait_flip(17000);
      if (st.buffer_set >= 0)
         sceVideoOutUnregisterBuffers(st.video, st.buffer_set);
      sceVideoOutClose(st.video);
      sceKernelDeleteEqueue(st.flip_queue);
   }
   for (i = 0; i < ORBIS_VK_IMAGES; i++)
   {
      if (st.images[i] != VK_NULL_HANDLE)
         st.vkDestroyImage(st.device, st.images[i], NULL);
      if (st.memory[i] != VK_NULL_HANDLE)
         st.vkFreeMemory(st.device, st.memory[i], NULL);
      st.images[i]    = VK_NULL_HANDLE;
      st.memory[i]    = VK_NULL_HANDLE;
      st.last_flip[i] = 0;
      st.acquired[i]  = false;
   }
   st.video      = 0;
   st.buffer_set = -1;
   st.ready      = false;
   st.flips      = 0;
   st.next       = 0;
   pthread_mutex_unlock(&flip_lock);
}

static uint32_t orbis_vk_memory_type(uint32_t bits)
{
   uint32_t i;
   VkPhysicalDeviceMemoryProperties mem;
   const VkMemoryPropertyFlags want =
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
      | VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT
      | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
   PFN_vkGetPhysicalDeviceMemoryProperties get =
      (PFN_vkGetPhysicalDeviceMemoryProperties)vk_icdGetInstanceProcAddr(
            st.instance, "vkGetPhysicalDeviceMemoryProperties");

   get(st.gpu, &mem);
   for (i = 0; i < mem.memoryTypeCount; i++)
      if ((bits & (1u << i)) && (mem.memoryTypes[i].propertyFlags & want) == want)
         return i;
   return UINT32_MAX;
}

static bool orbis_vk_open_video(void)
{
   unsigned i;
   int ret;
   OrbisVideoOutBufferAttribute attr;
   void *address[ORBIS_VK_IMAGES];
   uint32_t pitch = 0;

   if (st.ready)
      return true;

   /* The GPU shares the process' addresses: a mapped image is where
    * VideoOut finds it. */
   for (i = 0; i < ORBIS_VK_IMAGES; i++)
   {
      VkMemoryRequirements req;
      VkSubresourceLayout layout;
      VkDeviceSize offset;
      VkImageSubresource sub     = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0 };
      uint8_t *base              = NULL;
      VkImageCreateInfo info     = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
      VkMemoryAllocateInfo alloc = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };

      info.imageType     = VK_IMAGE_TYPE_2D;
      info.format        = ORBIS_VK_FORMAT;
      info.extent.width  = ORBIS_VK_WIDTH;
      info.extent.height = ORBIS_VK_HEIGHT;
      info.extent.depth  = 1;
      info.mipLevels     = 1;
      info.arrayLayers   = 1;
      info.samples       = VK_SAMPLE_COUNT_1_BIT;
      info.tiling        = VK_IMAGE_TILING_LINEAR;
      info.usage         = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                         | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                         | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                         | VK_IMAGE_USAGE_SAMPLED_BIT;
      if (st.vkCreateImage(st.device, &info, NULL, &st.images[i]) != VK_SUCCESS)
         goto error;
      st.vkGetImageMemoryRequirements(st.device, st.images[i], &req);

      alloc.allocationSize  = req.size + ORBIS_VK_FB_ALIGN;
      alloc.memoryTypeIndex = orbis_vk_memory_type(req.memoryTypeBits);
      if (     alloc.memoryTypeIndex == UINT32_MAX
            || st.vkAllocateMemory(st.device, &alloc, NULL, &st.memory[i])
               != VK_SUCCESS
            || st.vkMapMemory(st.device, st.memory[i], 0, VK_WHOLE_SIZE, 0,
               (void**)&base) != VK_SUCCESS)
         goto error;

      /* 2 MiB is more than any alignment an image asks for. */
      offset = (ORBIS_VK_FB_ALIGN - ((uintptr_t)base & (ORBIS_VK_FB_ALIGN - 1)))
             & (ORBIS_VK_FB_ALIGN - 1);
      if (st.vkBindImageMemory(st.device, st.images[i], st.memory[i], offset)
            != VK_SUCCESS)
         goto error;
      st.vkGetImageSubresourceLayout(st.device, st.images[i], &sub, &layout);
      address[i] = base + offset + layout.offset;
      pitch      = (uint32_t)(layout.rowPitch / 4);
      memset(address[i], 0, layout.rowPitch * ORBIS_VK_HEIGHT);
   }

   st.video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, NULL);
   if (st.video <= 0)
   {
      RARCH_ERR("[Vulkan] sceVideoOutOpen: 0x%08X.\n", (unsigned)st.video);
      st.video = 0;
      goto error;
   }
   sceKernelCreateEqueue(&st.flip_queue, "RetroArch flip");
   sceVideoOutAddFlipEvent(st.flip_queue, st.video, NULL);
   sceVideoOutSetFlipRate(st.video, ORBIS_VIDEO_OUT_FLIP_60HZ);

   memset(&attr, 0, sizeof(attr));
   sceVideoOutSetBufferAttribute(&attr,
         ORBIS_VIDEO_OUT_PIXEL_FORMAT_A8B8G8R8_SRGB,
         ORBIS_VIDEO_OUT_TILING_MODE_LINEAR,
         ORBIS_VIDEO_OUT_ASPECT_RATIO_16_9,
         ORBIS_VK_WIDTH, ORBIS_VK_HEIGHT, pitch);
   ret = sceVideoOutRegisterBuffers(st.video, 0, address, ORBIS_VK_IMAGES, &attr);
   if (ret < 0)
   {
      RARCH_ERR("[Vulkan] sceVideoOutRegisterBuffers: 0x%08X.\n", (unsigned)ret);
      st.buffer_set = -1;
      goto error;
   }
   st.buffer_set = ret;
   st.ready      = true;
   RARCH_LOG("[Vulkan] VideoOut: %u images, pitch %u.\n",
         ORBIS_VK_IMAGES, (unsigned)pitch);
   return true;

error:
   RARCH_ERR("[Vulkan] Could not set up VideoOut.\n");
   orbis_vk_close_video();
   return false;
}

/* VK_KHR_surface */

static VKAPI_ATTR void VKAPI_CALL orbis_vkDestroySurfaceKHR(VkInstance instance,
      VkSurfaceKHR surface, const VkAllocationCallbacks *alloc) { }

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkGetPhysicalDeviceSurfaceSupportKHR(
      VkPhysicalDevice gpu, uint32_t family, VkSurfaceKHR surface, VkBool32 *supported)
{
   *supported = VK_TRUE;
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
      VkPhysicalDevice gpu, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR *caps)
{
   memset(caps, 0, sizeof(*caps));
   caps->minImageCount           = ORBIS_VK_IMAGES;
   caps->maxImageCount           = ORBIS_VK_IMAGES;
   caps->currentExtent.width     = ORBIS_VK_WIDTH;
   caps->currentExtent.height    = ORBIS_VK_HEIGHT;
   caps->minImageExtent          = caps->currentExtent;
   caps->maxImageExtent          = caps->currentExtent;
   caps->maxImageArrayLayers     = 1;
   caps->supportedTransforms     = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
   caps->currentTransform        = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
   caps->supportedCompositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
   caps->supportedUsageFlags     = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT
                                 | VK_IMAGE_USAGE_TRANSFER_SRC_BIT
                                 | VK_IMAGE_USAGE_TRANSFER_DST_BIT
                                 | VK_IMAGE_USAGE_SAMPLED_BIT;
   return VK_SUCCESS;
}

/* Vulkan's convention for returning lists. */
#define ORBIS_VK_RETURN_LIST(list, num, count, out) \
   do { \
      uint32_t i_, n_ = (num); \
      if (!(out)) { *(count) = n_; return VK_SUCCESS; } \
      if (*(count) < n_) n_ = *(count); \
      for (i_ = 0; i_ < n_; i_++) (out)[i_] = (list)[i_]; \
      *(count) = n_; \
      return n_ < (num) ? VK_INCOMPLETE : VK_SUCCESS; \
   } while (0)

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkGetPhysicalDeviceSurfaceFormatsKHR(
      VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t *count, VkSurfaceFormatKHR *formats)
{
   static const VkSurfaceFormatKHR list[] = {
      { ORBIS_VK_FORMAT, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR } };
   ORBIS_VK_RETURN_LIST(list, 1u, count, formats);
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkGetPhysicalDeviceSurfacePresentModesKHR(
      VkPhysicalDevice gpu, VkSurfaceKHR surface, uint32_t *count, VkPresentModeKHR *modes)
{
   static const VkPresentModeKHR list[] = {
      VK_PRESENT_MODE_FIFO_KHR, VK_PRESENT_MODE_MAILBOX_KHR };
   ORBIS_VK_RETURN_LIST(list, 2u, count, modes);
}

/* VK_KHR_swapchain */

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkCreateSwapchainKHR(VkDevice device,
      const VkSwapchainCreateInfoKHR *info, const VkAllocationCallbacks *alloc,
      VkSwapchainKHR *swapchain)
{
   unsigned i;
   if (!orbis_vk_open_video())
      return VK_ERROR_INITIALIZATION_FAILED;
   pthread_mutex_lock(&flip_lock);
   for (i = 0; i < ORBIS_VK_IMAGES; i++)
      st.acquired[i] = false;
   st.mode = info->presentMode;
   pthread_mutex_unlock(&flip_lock);
   *swapchain = ORBIS_VK_SWAPCHAIN;
   return VK_SUCCESS;
}

/* The images stay: the last frame remains visible until the next one. */
static VKAPI_ATTR void VKAPI_CALL orbis_vkDestroySwapchainKHR(VkDevice device,
      VkSwapchainKHR swapchain, const VkAllocationCallbacks *alloc) { }

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkGetSwapchainImagesKHR(VkDevice device,
      VkSwapchainKHR swapchain, uint32_t *count, VkImage *images)
{
   ORBIS_VK_RETURN_LIST(st.images, (uint32_t)ORBIS_VK_IMAGES, count, images);
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkAcquireNextImageKHR(VkDevice device,
      VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore,
      VkFence fence, uint32_t *index)
{
   int found           = -1;
   uint64_t start      = sceKernelGetProcessTime();
   uint64_t timeout_us = timeout / 1000;

   for (;;)
   {
      unsigned i;
      int64_t shown;
      pthread_mutex_lock(&flip_lock);
      if (!st.ready)
      {
         pthread_mutex_unlock(&flip_lock);
         return VK_ERROR_OUT_OF_DATE_KHR;
      }
      shown = orbis_vk_shown();
      for (i = 0; i < ORBIS_VK_IMAGES && found < 0; i++)
      {
         unsigned n = (st.next + i) % ORBIS_VK_IMAGES;
         if (!st.acquired[n] && (!st.last_flip[n] || st.last_flip[n] < shown))
            found = (int)n;
      }
      if (found >= 0)
      {
         st.acquired[found] = true;
         st.next            = (found + 1) % ORBIS_VK_IMAGES;
      }
      pthread_mutex_unlock(&flip_lock);

      if (found >= 0)
         break;
      if (!timeout)
         return VK_NOT_READY;
      if (sceKernelGetProcessTime() - start >= timeout_us)
         return VK_TIMEOUT;
      orbis_vk_wait_flip(4000);
   }

   if (semaphore != VK_NULL_HANDLE || fence != VK_NULL_HANDLE)
   {
      VkResult res;
      VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
      if (semaphore != VK_NULL_HANDLE)
      {
         info.signalSemaphoreCount = 1;
         info.pSignalSemaphores    = &semaphore;
      }
      if (!st.num_queues)
         res = VK_ERROR_INITIALIZATION_FAILED;
      else
         res = orbis_vkQueueSubmit(st.queues[0].queue, 1, &info, fence);
      if (res != VK_SUCCESS)
      {
         pthread_mutex_lock(&flip_lock);
         st.acquired[found] = false;
         pthread_mutex_unlock(&flip_lock);
         return res;
      }
   }
   *index = (uint32_t)found;
   return VK_SUCCESS;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkQueuePresentKHR(VkQueue queue,
      const VkPresentInfoKHR *present)
{
   VkResult res   = VK_SUCCESS;
   uint32_t image = present->pImageIndices[0];

   if (present->waitSemaphoreCount)
   {
      uint32_t i;
      VkPipelineStageFlags stages[8];
      VkSubmitInfo info = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
      if (present->waitSemaphoreCount > 8)
         return VK_ERROR_OUT_OF_HOST_MEMORY;
      for (i = 0; i < present->waitSemaphoreCount; i++)
         stages[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
      info.waitSemaphoreCount = present->waitSemaphoreCount;
      info.pWaitSemaphores    = present->pWaitSemaphores;
      info.pWaitDstStageMask  = stages;
      res = orbis_vkQueueSubmit(queue, 1, &info, VK_NULL_HANDLE);
   }

   pthread_mutex_lock(&flip_lock);
   if (image >= ORBIS_VK_IMAGES || !st.ready)
      res = VK_ERROR_OUT_OF_DATE_KHR;
   else
   {
      st.acquired[image] = false;
      /* Without vsync (fast forward) a frame is dropped while another one
       * still waits for the display, so that the core is not slowed down. */
      if (     res == VK_SUCCESS
            && (  st.mode == VK_PRESENT_MODE_FIFO_KHR
               || orbis_vk_shown() == st.flips))
      {
         int64_t arg = st.flips + 1;
         int ret;
         pthread_mutex_lock(&queue_lock);
         ret = ac_ps4_submit_flip(st.video, image, ORBIS_VIDEO_OUT_FLIP_VSYNC, arg);
         if (ret)
         {
            /* Refused: wait for the GPU and flip from here. */
            st.vkQueueWaitIdle(queue);
            ret = sceVideoOutSubmitFlip(st.video, image,
                  ORBIS_VIDEO_OUT_FLIP_VSYNC, arg);
         }
         pthread_mutex_unlock(&queue_lock);
         if (!ret)
         {
            st.flips            = arg;
            st.last_flip[image] = arg;
         }
         else
         {
            static unsigned logged;
            if (logged++ < 8)
               RARCH_ERR("[Vulkan] Flip failed: 0x%08X.\n", (unsigned)ret);
         }
      }
   }
   pthread_mutex_unlock(&flip_lock);

   if (present->pResults)
      present->pResults[0] = res;
   return res;
}

/* Instance and device */

/* Adds one name to RADV's list of extensions. */
static VkResult orbis_vk_add_extension(VkResult res, const char *name,
      uint32_t version, uint32_t room, uint32_t *count, VkExtensionProperties *props)
{
   if (res != VK_SUCCESS)
      return res;
   if (!props)
   {
      (*count)++;
      return res;
   }
   if (*count >= room)
      return VK_INCOMPLETE;
   memset(&props[*count], 0, sizeof(*props));
   strncpy(props[*count].extensionName, name, VK_MAX_EXTENSION_NAME_SIZE - 1);
   props[*count].specVersion = version;
   (*count)++;
   return res;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkEnumerateInstanceExtensionProperties(
      const char *layer, uint32_t *count, VkExtensionProperties *props)
{
   uint32_t room = *count;
   PFN_vkEnumerateInstanceExtensionProperties real =
      (PFN_vkEnumerateInstanceExtensionProperties)vk_icdGetInstanceProcAddr(
            NULL, "vkEnumerateInstanceExtensionProperties");
   VkResult res  = real(layer, count, props);
   if (layer)
      return res;
   return orbis_vk_add_extension(res, VK_KHR_SURFACE_EXTENSION_NAME,
         VK_KHR_SURFACE_SPEC_VERSION, room, count, props);
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkEnumerateDeviceExtensionProperties(
      VkPhysicalDevice gpu, const char *layer, uint32_t *count, VkExtensionProperties *props)
{
   uint32_t room = *count;
   PFN_vkEnumerateDeviceExtensionProperties real =
      (PFN_vkEnumerateDeviceExtensionProperties)vk_icdGetInstanceProcAddr(
            st.instance, "vkEnumerateDeviceExtensionProperties");
   VkResult res  = real(gpu, layer, count, props);
   if (layer)
      return res;
   return orbis_vk_add_extension(res, VK_KHR_SWAPCHAIN_EXTENSION_NAME,
         VK_KHR_SWAPCHAIN_SPEC_VERSION, room, count, props);
}

/* Extensions that RADV does not know about. Returns a list to free. */
static const char **orbis_vk_strip(const char *const *names, uint32_t *count, const char *name)
{
   uint32_t i, n     = 0;
   const char **list = (const char**)malloc((*count + 1) * sizeof(*list));
   if (!list)
      return NULL;
   for (i = 0; i < *count; i++)
      if (strcmp(names[i], name))
         list[n++] = names[i];
   *count = n;
   return list;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkCreateInstance(
      const VkInstanceCreateInfo *create, const VkAllocationCallbacks *alloc,
      VkInstance *instance)
{
   VkResult res;
   VkInstanceCreateInfo info  = *create;
   PFN_vkCreateInstance real  = (PFN_vkCreateInstance)
      vk_icdGetInstanceProcAddr(NULL, "vkCreateInstance");
   const char **names         = orbis_vk_strip(info.ppEnabledExtensionNames,
         &info.enabledExtensionCount, VK_KHR_SURFACE_EXTENSION_NAME);
   if (!names)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   info.ppEnabledExtensionNames = names;
   res = real(&info, alloc, instance);
   free(names);
   if (res == VK_SUCCESS)
      st.instance = *instance;
   return res;
}

static VKAPI_ATTR VkResult VKAPI_CALL orbis_vkCreateDevice(VkPhysicalDevice gpu,
      const VkDeviceCreateInfo *create, const VkAllocationCallbacks *alloc,
      VkDevice *device)
{
   VkResult res;
   VkDeviceCreateInfo info   = *create;
   PFN_vkCreateDevice real   = (PFN_vkCreateDevice)
      vk_icdGetInstanceProcAddr(st.instance, "vkCreateDevice");
   const char **names        = orbis_vk_strip(info.ppEnabledExtensionNames,
         &info.enabledExtensionCount, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
   if (!names)
      return VK_ERROR_OUT_OF_HOST_MEMORY;
   info.ppEnabledExtensionNames = names;
   res = real(gpu, &info, alloc, device);
   free(names);
   if (res != VK_SUCCESS)
      return res;

   st.gpu                 = gpu;
   st.device              = *device;
   st.num_queues          = 0;
   st.buffer_set          = -1;
   st.vkGetDeviceProcAddr = (PFN_vkGetDeviceProcAddr)
      vk_icdGetInstanceProcAddr(st.instance, "vkGetDeviceProcAddr");
#define X(name) st.name = (PFN_##name)st.vkGetDeviceProcAddr(st.device, #name);
   ORBIS_VK_DEVICE_FUNCS(X)
#undef X
   return res;
}

static VKAPI_ATTR void VKAPI_CALL orbis_vkDestroyDevice(VkDevice device,
      const VkAllocationCallbacks *alloc)
{
   unsigned i;
   if (device == VK_NULL_HANDLE)
      return;
   if (device == st.device)
   {
      orbis_vkDeviceWaitIdle(device);
      orbis_vk_close_video();
      for (i = 0; i < st.num_queues; i++)
         if (st.queues[i].pool != VK_NULL_HANDLE)
            st.vkDestroyCommandPool(device, st.queues[i].pool, NULL);
      st.num_queues = 0;
      st.device     = VK_NULL_HANDLE;
   }
   st.vkDestroyDevice(device, alloc);
}

VkResult orbis_vulkan_create_surface(VkSurfaceKHR *surface)
{
   *surface = ORBIS_VK_SURFACE;
   return VK_SUCCESS;
}

/* Lookup */

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL orbis_vkGetDeviceProcAddr(
      VkDevice device, const char *name);

#define F(name) { #name, (PFN_vkVoidFunction)orbis_##name }
static const struct { const char *name; PFN_vkVoidFunction func; }
orbis_vk_instance_table[] = {
   { "vkGetInstanceProcAddr", (PFN_vkVoidFunction)orbis_vulkan_get_instance_proc_addr },
   F(vkCreateInstance),
   F(vkCreateDevice),
   F(vkGetDeviceProcAddr),
   F(vkEnumerateInstanceExtensionProperties),
   F(vkEnumerateDeviceExtensionProperties),
   F(vkDestroySurfaceKHR),
   F(vkGetPhysicalDeviceSurfaceSupportKHR),
   F(vkGetPhysicalDeviceSurfaceCapabilitiesKHR),
   F(vkGetPhysicalDeviceSurfaceFormatsKHR),
   F(vkGetPhysicalDeviceSurfacePresentModesKHR),
}, orbis_vk_device_table[] = {
   F(vkGetDeviceProcAddr),
   F(vkDestroyDevice),
   F(vkGetDeviceQueue),
   F(vkGetDeviceQueue2),
   F(vkDeviceWaitIdle),
   F(vkQueueWaitIdle),
   F(vkQueueSubmit),
   F(vkCreateSwapchainKHR),
   F(vkDestroySwapchainKHR),
   F(vkGetSwapchainImagesKHR),
   F(vkAcquireNextImageKHR),
   F(vkQueuePresentKHR),
};
#undef F

static PFN_vkVoidFunction orbis_vk_device_func(const char *name)
{
   unsigned i;
   for (i = 0; i < sizeof(orbis_vk_device_table) / sizeof(orbis_vk_device_table[0]); i++)
      if (!strcmp(name, orbis_vk_device_table[i].name))
         return orbis_vk_device_table[i].func;
   return NULL;
}

static VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL orbis_vkGetDeviceProcAddr(
      VkDevice device, const char *name)
{
   PFN_vkVoidFunction func = orbis_vk_device_func(name);
   /* It would bypass this file, and nothing here uses it. */
   if (!strncmp(name, "vkQueueSubmit2", 14))
      return NULL;
   return func ? func : st.vkGetDeviceProcAddr(device, name);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL orbis_vulkan_get_instance_proc_addr(
      VkInstance instance, const char *name)
{
   unsigned i;
   PFN_vkVoidFunction func;
   for (i = 0; i < sizeof(orbis_vk_instance_table) / sizeof(orbis_vk_instance_table[0]); i++)
      if (!strcmp(name, orbis_vk_instance_table[i].name))
         return orbis_vk_instance_table[i].func;
   /* Device functions are only known once there is an instance. */
   if (instance != VK_NULL_HANDLE && (func = orbis_vk_device_func(name)))
      return func;
   if (!strncmp(name, "vkQueueSubmit2", 14))
      return NULL;
   return vk_icdGetInstanceProcAddr(instance, name);
}
