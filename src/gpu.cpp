#include "gpu.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <dlfcn.h>

#include <algorithm>

namespace pogue {

Card FindCard()
{
  Card best;
  void* library = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
  const auto get = library ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr")) : nullptr;
  const auto create = get ? reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance")) : nullptr;
  VkApplicationInfo program{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "pogue", 1, nullptr, 0, VK_API_VERSION_1_1};
  VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &program, 0, nullptr, 0, nullptr};
  VkInstance instance = VK_NULL_HANDLE;
  if (!create || create(&info, nullptr, &instance) != VK_SUCCESS) return best;
  const auto list = reinterpret_cast<PFN_vkEnumeratePhysicalDevices>(get(instance, "vkEnumeratePhysicalDevices"));
  const auto describe = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties>(get(instance, "vkGetPhysicalDeviceProperties"));
  const auto measure = reinterpret_cast<PFN_vkGetPhysicalDeviceMemoryProperties>(get(instance, "vkGetPhysicalDeviceMemoryProperties"));
  const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(get(instance, "vkDestroyInstance"));
  uint32_t count = 0;
  list(instance, &count, nullptr);
  std::vector<VkPhysicalDevice> cards(count);
  if (count && list(instance, &count, cards.data()) < 0) count = 0;
  int worth = -1;
  for (uint32_t i = 0; i < count; ++i)
  {
    VkPhysicalDeviceProperties card;
    describe(cards[i], &card);
    VkPhysicalDeviceMemoryProperties memory;
    measure(cards[i], &memory);
    uint64_t own = 0;
    for (uint32_t heap = 0; heap < memory.memoryHeapCount; ++heap)
      if (memory.memoryHeaps[heap].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) own = std::max<uint64_t>(own, memory.memoryHeaps[heap].size);
    const bool discrete = card.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
    const int now = discrete ? 3 : card.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : card.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU ? 0 : 1;
    const int size = discrete ? int(own >> 20) : 0;
    if (now < worth || (now == worth && size <= best.memory)) continue;
    worth = now;
    best = {true, int(i), now == 0, size, card.deviceName};
  }
  destroy(instance, nullptr);
  return best;
}

} // namespace pogue
