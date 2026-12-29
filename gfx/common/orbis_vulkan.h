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

#ifndef ORBIS_VULKAN_H__
#define ORBIS_VULKAN_H__

#include <boolean.h>
#include <vulkan/vulkan.h>

#define ORBIS_VK_WIDTH  1920
#define ORBIS_VK_HEIGHT 1080

/* The entry point of the Vulkan driver linked into the executable, with
 * surfaces and swapchains added. See orbis_vulkan.c. */
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL orbis_vulkan_get_instance_proc_addr(
      VkInstance instance, const char *name);

VkResult orbis_vulkan_create_surface(VkSurfaceKHR *surface);

#endif
